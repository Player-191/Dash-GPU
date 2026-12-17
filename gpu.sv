// Single-clock, single-buffer prototype. Read only while idle.
module gpu(
 input logic clk, reset, start, clear,
 input logic [7:0] ax,ay,bx,by,cx,cy,
 input logic [23:0] color,
 input logic [7:0] depth,
 input logic smooth_en,
 input logic [7:0] depth_b,depth_c,light_a,light_b,light_c,
 input logic [7:0] read_x,read_y,
 output logic [15:0] read_pixel,
 output logic busy,done
);
 localparam integer W=240,H=160;
 logic [15:0] pixels[0:W*H-1];
 logic [7:0] zbuf[0:W*H-1];
 logic [7:0] draw_z,old_z;
 logic [15:0] pending_addr,pending_color;
 logic pending,draw_done;
 logic clearing,drawing,valid,finished;
 logic [15:0] cursor,fill;
 logic [7:0] x,y;
 logic [23:0] rgb;
 function automatic [15:0] pack565(input logic [23:0] c);
   pack565={c[23:19],c[15:10],c[7:3]};
 endfunction
 function automatic [15:0] addr(input logic [7:0] px,py);
   addr=py*16'd240+{8'd0,px};
 endfunction
 logic [16:0] wa,wb,wc,area2;
 logic [7:0] za,zb,zc,la,lb,lc;
 logic [8:0] occupied;
 logic [15:0] address_pipe[0:8];
 logic [7:0] z_out,l_out;
 // The raster keeps area2 and rgb stable until the next draw.
 // Hold off the next command until the final depth comparison commits.
 assign busy=clearing || drawing || finished || (|occupied) || pending;
 raster core(.clk,.reset,.start(start && !busy && !clear),.ready(1'b1),
   .wa,.wb,.wc,.area2,.ax,.ay,.bx,.by,.cx,.cy,.color,.busy(drawing),.valid,.done(finished),.x,.y,.rgb);
 logic clear_done;
 assign done=clear_done || draw_done;
 always_ff @(posedge clk) begin
   clear_done<=0;
   if(reset) clearing<=0;
   else if(start && !busy && clear) begin
     fill<=pack565(color); cursor<=0; clearing<=1;
   end else if(clearing) begin
     if(cursor==16'd38399) begin clearing<=0; clear_done<=1; end
     else cursor<=cursor+1'b1;
   end
 end
 // A raster visits each address once. Drain the last comparison before
 // accepting a new triangle, avoiding any read-after-write hazard.
 wire sample_valid=valid && x<240 && y<160;
 attribute_divider z_interp(.clk,.wa,.wb,.wc,.area2,.a(za),.b(zb),.c(zc),.value(z_out));
 attribute_divider l_interp(.clk,.wa,.wb,.wc,.area2,.a(la),.b(lb),.c(lc),.value(l_out));

 // Exact round-to-nearest channel * intensity / 255.
 function automatic [7:0] shade(input logic [7:0] channel,intensity);
   logic [15:0] t;
   t=channel*intensity+16'd128;
   shade=8'((t+{8'b0,t[15:8]})>>8);
 endfunction
 wire [23:0] lit={shade(rgb[23:16],l_out),shade(rgb[15:8],l_out),shade(rgb[7:0],l_out)};
 wire pass=pending && draw_z<=old_z;
 logic draining;
 always_ff @(posedge clk) begin
   if(start && !busy && !clear) begin
     za<=depth; zb<=smooth_en ? depth_b : depth; zc<=smooth_en ? depth_c : depth;
     la<=smooth_en ? light_a : 8'd255;
     lb<=smooth_en ? light_b : 8'd255;
     lc<=smooth_en ? light_c : 8'd255;
   end
   occupied<=reset ? 0 : {occupied[7:0],sample_valid};
   address_pipe[0]<=addr(x,y);
   for(int i=1;i<=8;i++) address_pipe[i]<=address_pipe[i-1];
   pending<=!reset && occupied[8];
   draw_done<=!reset && (finished || draining) && !(|occupied);
   draining<=!reset && (finished || draining) && (|occupied);
   if(occupied[8]) begin
     old_z<=zbuf[address_pipe[8]];
     pending_addr<=address_pipe[8];
     pending_color<=pack565(lit);
     draw_z<=z_out;
   end
   if(!reset && (clearing || pass)) begin
     pixels[clearing ? cursor : pending_addr] <= clearing ? fill : pending_color;
     zbuf[clearing ? cursor : pending_addr] <= clearing ? 8'hff : draw_z;
   end
   if(!busy && read_x<240 && read_y<160)
     read_pixel<=pixels[addr(read_x,read_y)];
   else read_pixel<=0;
 end
endmodule

// One weighted sum followed by eight binary long-division stages.
// For covered pixels sum <= 130050 * 255, which fits in 25 bits.
// Inputs are meaningful only for covered pixels; occupied tracks validity.
module attribute_divider(
 input logic clk,
 input logic [16:0] wa,wb,wc,area2,
 input logic [7:0] a,b,c,
 output logic [7:0] value
);
 logic [24:0] rem[0:8];
 logic [7:0] quotient[0:8];
 always_ff @(posedge clk) begin
   rem[0]<=wa*a+wb*b+wc*c;
   quotient[0]<=0;
 end
 for(genvar i=0;i<8;i++) begin : divide
   wire [24:0] trial={8'b0,area2}<<(7-i);
   wire take=rem[i]>=trial;
   always_ff @(posedge clk) begin
     rem[i+1]<=take ? rem[i]-trial : rem[i];
     quotient[i+1]<={quotient[i][6:0],take};
   end
 end
 assign value=quotient[8];
endmodule
