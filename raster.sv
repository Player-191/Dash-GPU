// Pixel centers, integer vertices, y increases downwards.
// v0.6: 10-bit vertices and edges for resolutions up to 1024 x 1024.
module raster(
 input logic clk, reset, start, ready,
 input logic [9:0] ax,ay,bx,by,cx,cy,
 input logic [23:0] color,
 output logic [20:0] wa,wb,wc,area2,
 output logic busy,valid,done,
 output logic [9:0] x,y,
 output logic [23:0] rgb
);
 function automatic [9:0] lo(input logic [9:0] a,b,c);
   lo=a<b ? (a<c?a:c) : (b<c?b:c);
 endfunction
 function automatic [9:0] hi(input logic [9:0] a,b,c);
   hi=a>b ? (a>c?a:c) : (b>c?b:c);
 endfunction
 // The setup unit time-shares a pair of multipliers over four cycles.
 // Signed widths: deltas fit 11 bits, twice a delta plus one fits 12,
 // and |edge| <= 2*1023*2047+1 < 2^22, including the tie-break bias.
 // Twice the largest box area is 2*1023*1023 = 2,093,058 < 2^21.
 localparam [2:0] IDLE=0, AREA=1, EDGE0=2, EDGE1=3, EDGE2=4, SCAN=5;
 logic [2:0] state;
 logic [9:0] vx[0:2],vy[0:2],left,right,bottom;
 logic signed [23:0] e[0:2],row[0:2];
 logic signed [11:0] sx[0:2],sy[0:2];
 logic flip;
 // Undo the top-left coverage bias before using the edges as weights.
 // For covered samples the three values sum to twice the unsigned area.
 logic [2:0] bias;
 assign wa=e[1][20:0]+21'(bias[1]);
 assign wb=e[2][20:0]+21'(bias[2]);
 assign wc=e[0][20:0]+21'(bias[0]);
 logic [9:0] x1,x2,y1,y2;
 logic signed [10:0] dx,dy;
 logic signed [11:0] px,py;
 logic signed [23:0] cross_value,initial_edge;
 function automatic signed [10:0] delta(input logic [9:0] a,b);
   delta=$signed({1'b0,a})-$signed({1'b0,b});
 endfunction
 always_comb begin
   case(state)
     EDGE1: begin x1=vx[1]; y1=vy[1]; x2=vx[2]; y2=vy[2]; end
     EDGE2: begin x1=vx[2]; y1=vy[2]; x2=vx[0]; y2=vy[0]; end
     default: begin x1=vx[0]; y1=vy[0]; x2=vx[1]; y2=vy[1]; end
   endcase
   dx=delta(x2,x1); dy=delta(y2,y1);
   if(state==AREA) begin
     px={delta(vx[2],x1),1'b0}; py={delta(vy[2],y1),1'b0};
   end else begin
     px={delta(left,x1),1'b1}; py={delta(y,y1),1'b1};
   end
   cross_value=dx*py-dy*px;
   initial_edge=flip ? -cross_value : cross_value;
   if((dy<0 || (dy==0 && dx>0))==flip) initial_edge=initial_edge-1'b1;
 end
 assign busy=state!=IDLE;
 assign valid=state==SCAN && e[0]>=0 && e[1]>=0 && e[2]>=0;
 always_ff @(posedge clk) begin
   done<=0;
   if(reset) state<=IDLE;
   else case(state)
     IDLE: if(start) begin
       state<=AREA; rgb<=color;
       vx[0]<=ax;vx[1]<=bx;vx[2]<=cx;
       vy[0]<=ay;vy[1]<=by;vy[2]<=cy;
       x<=lo(ax,bx,cx);left<=lo(ax,bx,cx);y<=lo(ay,by,cy);
       right<=hi(ax,bx,cx)-1'b1;bottom<=hi(ay,by,cy)-1'b1;
     end
     AREA: begin
       flip<=cross_value<0;
       area2<=cross_value<0 ? -cross_value[20:0] : cross_value[20:0];
       if(cross_value==0) begin state<=IDLE; done<=1; end
       else state<=EDGE0;
     end
     EDGE0,EDGE1,EDGE2: begin
       state<=state+1'b1;
       for(int i=0;i<3;i++) if(state==3'(i+2)) begin
         bias[i]<=((dy<0 || (dy==0 && dx>0))==flip);
         e[i]<=initial_edge; row[i]<=initial_edge;
         sx[i]<=flip ? $signed({dy,1'b0}) : -$signed({dy,1'b0});
         sy[i]<=flip ? -$signed({dx,1'b0}) : $signed({dx,1'b0});
       end
     end
     SCAN: if(!valid || ready) begin
       if(x==right && y==bottom) begin state<=IDLE; done<=1; end
       else if(x==right) begin
         y<=y+1; x<=left;
         for(int i=0;i<3;i++) begin
           row[i]<=row[i]+{{12{sy[i][11]}},sy[i]};
           e[i]<=row[i]+{{12{sy[i][11]}},sy[i]};
         end
       end else begin
         x<=x+1;
         for(int i=0;i<3;i++) e[i]<=e[i]+{{12{sx[i][11]}},sx[i]};
       end
     end
     default: state<=IDLE;
   endcase
 end
endmodule
