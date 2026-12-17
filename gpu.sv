// Single-clock, single-buffer prototype. Read only while idle.
module gpu(
 input logic clk, reset, start, clear,
 input logic [7:0] ax,ay,bx,by,cx,cy,
 input logic [23:0] color,
 input logic [7:0] depth,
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
 assign busy=clearing || drawing || finished;
 raster core(.clk,.reset,.start(start && !busy && !clear),.ready(1'b1),
   .ax,.ay,.bx,.by,.cx,.cy,.color,.busy(drawing),.valid,.done(finished),.x,.y,.rgb);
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
 wire pass=pending && draw_z<=old_z;
 always_ff @(posedge clk) begin
   pending<=!reset && sample_valid;
   draw_done<=!reset && finished;
   if(start && !busy && !clear) draw_z<=depth;
   if(sample_valid) begin
     old_z<=zbuf[addr(x,y)];
     pending_addr<=addr(x,y);
     pending_color<=pack565(rgb);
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
