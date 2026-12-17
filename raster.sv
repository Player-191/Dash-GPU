// Pixel centers, integer vertices, y increases downwards.
module raster(
 input logic clk, reset, start, ready,
 input logic [7:0] ax,ay,bx,by,cx,cy,
 input logic [23:0] color,
 output logic busy,valid,done,
 output logic [7:0] x,y,
 output logic [23:0] rgb
);
 function automatic integer lo(input integer a,b,c);
   lo=a<b ? (a<c?a:c) : (b<c?b:c);
 endfunction
 function automatic integer hi(input integer a,b,c);
   hi=a>b ? (a>c?a:c) : (b>c?b:c);
 endfunction
 integer vx[0:3],vy[0:3],dx[0:2],dy[0:2],area,x0,y0;
 logic [7:0] left,right,bottom;
 integer e[0:2],row[0:2],sx[0:2],sy[0:2];
 always_comb begin
   vx[0]={24'b0,ax}; vx[1]={24'b0,bx}; vx[2]={24'b0,cx}; vx[3]=vx[0];
   vy[0]={24'b0,ay}; vy[1]={24'b0,by}; vy[2]={24'b0,cy}; vy[3]=vy[0];
   area=(vx[1]-vx[0])*(vy[2]-vy[0])-(vx[2]-vx[0])*(vy[1]-vy[0]);
   x0=lo(vx[0],vx[1],vx[2]); y0=lo(vy[0],vy[1],vy[2]);
   for(int i=0;i<3;i++) begin
     dx[i]=area<0?vx[i]-vx[i+1]:vx[i+1]-vx[i];
     dy[i]=area<0?vy[i]-vy[i+1]:vy[i+1]-vy[i];
   end
 end
 assign valid=busy && e[0]>=0 && e[1]>=0 && e[2]>=0;
 always_ff @(posedge clk) begin
   done<=0;
   if(reset) busy<=0;
   else if(!busy && start) begin
     busy<=area!=0; done<=area==0; rgb<=color;
     x<=x0[7:0]; left<=x0[7:0]; y<=y0[7:0];
     right<=8'(hi(vx[0],vx[1],vx[2])-1);
     bottom<=8'(hi(vy[0],vy[1],vy[2])-1);
     for(int i=0;i<3;i++) begin
       integer initial_edge;
       // Non-inclusive edges get a one-unit bias for the top-left rule.
       initial_edge=dx[i]*(2*(y0-vy[i])+1)-dy[i]*(2*(x0-vx[i])+1)
                    - ((dy[i]<0 || (dy[i]==0 && dx[i]>0))?0:1);
       row[i]<=initial_edge; e[i]<=initial_edge;
       sx[i]<=-2*dy[i]; sy[i]<=2*dx[i];
     end
   end else if(busy && (!valid || ready)) begin
     if(x==right && y==bottom) begin busy<=0; done<=1; end
     else if(x==right) begin
       y<=y+1; x<=left;
       for(int i=0;i<3;i++) begin
         row[i]<=row[i]+sy[i]; e[i]<=row[i]+sy[i];
       end
     end else begin
       x<=x+1;
       for(int i=0;i<3;i++) e[i]<=e[i]+sx[i];
     end
   end
 end
endmodule
