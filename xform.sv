// v0.8 development: fixed-point vertex transform, perspective divide and
// viewport transform.
// Object-space vertices and the row-major 4x4 matrix are signed Q6.12
// (18-bit). clip = M * (x, y, z, 1) is formed in Q12.24 and stored as
// signed Q20.12 (32-bit, arithmetic >> 12). A non-positive w is not clipped
// (host keeps geometry in front of the camera); it is treated as 1.
// screen = centre + (x/w) * half in 8.8 pixels, rounded to nearest integer
// and clamped to the 10-bit raster range 0..1023. One vertex takes
// 1 (DINIT) + 24 (divide) + 1 (FIN) cycles after its four MAC rows.
module xform #(
  parameter integer W=240,
  parameter integer H=160
)(
  input logic clk, reset, start,
  input logic signed [17:0] m00,m01,m02,m03,m10,m11,m12,m13,
  input logic signed [17:0] m20,m21,m22,m23,m30,m31,m32,m33,
  input logic signed [17:0] v0x,v0y,v0z,v1x,v1y,v1z,v2x,v2y,v2z,
  output logic [9:0] x0,y0,x1,y1,x2,y2,
  output logic busy, done
);
 localparam [2:0] S_IDLE=0, S_MAC=1, S_DINIT=2, S_DIV=3, S_FIN=4;
 localparam [17:0] SXC = 18'(W*128);
 localparam [17:0] SYC = 18'(H*128);
 logic [2:0] state;
 logic [1:0] vi, row;
 logic [4:0] bitc;
 logic signed [31:0] clip[0:2][0:3];
 logic [23:0] qx,qy;
 logic [49:0] remx,remy;
 logic [31:0] wreg;
 logic sxn,syn;

 function automatic logic signed [17:0] mv(input logic [1:0] i,input logic [1:0] j);
   case(i)
     2'd0: case(j) 2'd0:mv=m00; 2'd1:mv=m01; 2'd2:mv=m02; default:mv=m03; endcase
     2'd1: case(j) 2'd0:mv=m10; 2'd1:mv=m11; 2'd2:mv=m12; default:mv=m13; endcase
     2'd2: case(j) 2'd0:mv=m20; 2'd1:mv=m21; 2'd2:mv=m22; default:mv=m23; endcase
     default: case(j) 2'd0:mv=m30; 2'd1:mv=m31; 2'd2:mv=m32; default:mv=m33; endcase
   endcase
 endfunction
 function automatic logic signed [17:0] vv(input logic [1:0] i,input logic [1:0] c);
   case(i)
     2'd0: case(c) 2'd0:vv=v0x; 2'd1:vv=v0y; default:vv=v0z; endcase
     2'd1: case(c) 2'd0:vv=v1x; 2'd1:vv=v1y; default:vv=v1z; endcase
     default: case(c) 2'd0:vv=v2x; 2'd1:vv=v2y; default:vv=v2z; endcase
   endcase
 endfunction

 logic signed [35:0] p0,p1,p2,p3;
 logic signed [37:0] acc;
 always_comb begin
   p0=mv(row,2'd0)*vv(vi,2'd0);
   p1=mv(row,2'd1)*vv(vi,2'd1);
   p2=mv(row,2'd2)*vv(vi,2'd2);
   p3=mv(row,2'd3)*18'sd4096;
   acc={p0[35],p0[35],p0}+{p1[35],p1[35],p1}+{p2[35],p2[35],p2}+{p3[35],p3[35],p3};
 end

 logic signed [31:0] cxv, cyv, cwv;
 logic [31:0] wpos, axm, aym;
 logic [49:0] nxw, nyw;
 always_comb begin
   cxv=clip[vi][0]; cyv=clip[vi][1]; cwv=clip[vi][3];
   wpos = (cwv[31]==1'b0 && cwv!=32'd0) ? cwv : 32'd1;
   axm = cxv[31] ? 32'(-cxv) : 32'(cxv);
   aym = cyv[31] ? 32'(-cyv) : 32'(cyv);
   nxw = {18'd0,axm} * {32'd0,SXC};
   nyw = {18'd0,aym} * {32'd0,SYC};
 end
 wire [49:0] halfw = {19'd0, wpos[31:1]};
 wire [49:0] trial = {18'd0, wreg} << bitc;

 // post-divide rounding: 8.8 signed screen coordinate
 wire signed [25:0] qxs = sxn ? -$signed({2'b0,qx}) : $signed({2'b0,qx});
 wire signed [25:0] qys = syn ? -$signed({2'b0,qy}) : $signed({2'b0,qy});
 wire signed [25:0] sx8 = 26'(SXC) + qxs;
 wire signed [25:0] sy8 = 26'(SYC) - qys;
 wire signed [25:0] sxp = (sx8 + 26'sd128) >>> 8;
 wire signed [25:0] syp = (sy8 + 26'sd128) >>> 8;
 wire [9:0] sxf = (sxp[25] ? 10'd0 : (sxp > 26'sd1023 ? 10'd1023 : sxp[9:0]));
 wire [9:0] syf = (syp[25] ? 10'd0 : (syp > 26'sd1023 ? 10'd1023 : syp[9:0]));

 always_ff @(posedge clk) begin
   done<=1'b0;
   if(reset) state<=S_IDLE;
   else case(state)
     S_IDLE: if(start) begin vi<=0; row<=0; state<=S_MAC; end
     S_MAC: begin
       clip[vi][row]<=32'(acc >>> 12);
       if(row==2'd3) begin
         row<=0;
         if(vi==2'd2) begin vi<=0; state<=S_DINIT; end
         else vi<=vi+1'b1;
       end else row<=row+1'b1;
     end
     S_DINIT: begin
       wreg<=wpos; sxn<=cxv[31]; syn<=cyv[31];
       remx<=nxw+halfw; remy<=nyw+halfw;
       qx<=0; qy<=0; bitc<=5'd23; state<=S_DIV;
     end
     S_DIV: begin
       if(remx>=trial) begin remx<=remx-trial; qx<=qx|(24'd1<<bitc); end
       if(remy>=trial) begin remy<=remy-trial; qy<=qy|(24'd1<<bitc); end
       if(bitc==0) state<=S_FIN; else bitc<=bitc-1'b1;
     end
     S_FIN: begin
       case(vi)
         2'd0: begin x0<=sxf; y0<=syf; end
         2'd1: begin x1<=sxf; y1<=syf; end
         default: begin x2<=sxf; y2<=syf; end
       endcase
       if(vi==2'd2) begin done<=1'b1; state<=S_IDLE; end
       else begin vi<=vi+1'b1; state<=S_DINIT; end
     end
     default: state<=S_IDLE;
   endcase
 end
 assign busy=(state!=S_IDLE);
endmodule
