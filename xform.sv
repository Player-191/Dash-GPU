// v0.8: vertex stage. Either a fixed-point 4x4 Q6.12 transform (sh_en=0)
// or a programmable vertex shader (sh_en=1) runs over the three vertices,
// then a 24-bit shift-subtract perspective divide (x and y in parallel) and
// viewport transform produce 11-bit screen coordinates (0..2047) and an
// 8-bit per-vertex light value from shader register R12.
module xform #(
  parameter integer W=240,
  parameter integer H=160
)(
  input logic clk, reset, start,
  input logic signed [17:0] m00,m01,m02,m03,m10,m11,m12,m13,
  input logic signed [17:0] m20,m21,m22,m23,m30,m31,m32,m33,
  input logic signed [17:0] v0x,v0y,v0z,v1x,v1y,v1z,v2x,v2y,v2z,
  input logic sh_en,
  input logic clip_mode,
  input logic [5:0] v_entry,
  input logic sh_pwe,
  input logic [5:0] sh_paddr,
  input logic [23:0] sh_pdata,
  input logic sh_uwe,
  input logic [4:0] sh_uaddr,
  input logic [23:0] sh_udata,
  output logic [10:0] x0,y0,x1,y1,x2,y2,
  output logic [7:0] l0,l1,l2,
  output logic signed [31:0] cx0,cy0,cw0,cx1,cy1,cw1,cx2,cy2,cw2,
  output logic busy, done
);
 localparam [3:0] S_IDLE=0, S_MAC=1, S_DINIT=2, S_DIV=3, S_FIN=4, S_VRUN=5, S_VWAIT=6;
 localparam [17:0] SXC = 18'(W*128);
 localparam [17:0] SYC = 18'(H*128);
 logic [3:0] state;
 logic [1:0] vi, row;
 logic [4:0] bitc;
 logic signed [31:0] clip[0:2][0:3];
 logic [7:0] lv[0:2];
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

 // fixed transform path
 logic signed [35:0] p0,p1,p2,p3;
 logic signed [37:0] acc;
 always_comb begin
   p0=mv(row,2'd0)*vv(vi,2'd0);
   p1=mv(row,2'd1)*vv(vi,2'd1);
   p2=mv(row,2'd2)*vv(vi,2'd2);
   p3=mv(row,2'd3)*18'sd4096;
   acc={p0[35],p0[35],p0}+{p1[35],p1[35],p1}+{p2[35],p2[35],p2}+{p3[35],p3[35],p3};
 end

 // programmable vertex shader path
 wire signed [17:0] vcx=vv(vi,2'd0), vcy=vv(vi,2'd1), vcz=vv(vi,2'd2);
 wire signed [23:0] sh_in0={vcx[17],vcx[17],vcx[17],vcx[17],vcx[17],vcx[17],vcx};
 wire signed [23:0] sh_in1={vcy[17],vcy[17],vcy[17],vcy[17],vcy[17],vcy[17],vcy};
 wire signed [23:0] sh_in2={vcz[17],vcz[17],vcz[17],vcz[17],vcz[17],vcz[17],vcz};
 wire signed [23:0] sh_in3=24'sd4096;
 wire signed [23:0] sh_o0,sh_o1,sh_o2,sh_o3,sh_o4;
 wire sh_busy,sh_done;
 shader_core vs(.clk,.reset,
   .pwe(sh_pwe),.paddr(sh_paddr),.pdata(sh_pdata),
   .uwe(sh_uwe),.uaddr(sh_uaddr),.udata(sh_udata),
   .start(state==S_VRUN),.entry(v_entry),
   .in0(sh_in0),.in1(sh_in1),.in2(sh_in2),.in3(sh_in3),
   .o0(sh_o0),.o1(sh_o1),.o2(sh_o2),.o3(sh_o3),.o4(sh_o4),
   .busy(sh_busy),.done(sh_done));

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

 wire signed [25:0] qxs = sxn ? -$signed({2'b0,qx}) : $signed({2'b0,qx});
 wire signed [25:0] qys = syn ? -$signed({2'b0,qy}) : $signed({2'b0,qy});
 wire signed [25:0] sx8 = 26'(SXC) + qxs;
 wire signed [25:0] sy8 = 26'(SYC) - qys;
 wire signed [25:0] sxp = (sx8 + 26'sd128) >>> 8;
 wire signed [25:0] syp = (sy8 + 26'sd128) >>> 8;
 wire [10:0] sxf = (sxp[25] ? 11'd0 : (sxp > 26'sd2047 ? 11'd2047 : sxp[10:0]));
 wire [10:0] syf = (syp[25] ? 11'd0 : (syp > 26'sd2047 ? 11'd2047 : syp[10:0]));

 always_ff @(posedge clk) begin
   done<=1'b0;
   if(reset) state<=S_IDLE;
   else case(state)
     S_IDLE: if(start) begin
       vi<=0; row<=0;
       if(sh_en) state<=S_VRUN; else state<=S_MAC;
     end
     S_MAC: begin
       clip[vi][row]<=32'(acc >>> 12);
       if(row==2'd3) begin
         row<=0;
         if(vi==2'd2) begin
           if(clip_mode) begin done<=1'b1; state<=S_IDLE; end
           else begin vi<=0; state<=S_DINIT; end
         end else vi<=vi+1'b1;
       end else row<=row+1'b1;
     end
     S_VRUN: state<=S_VWAIT;
     S_VWAIT: if(sh_done) begin
       clip[vi][0]<=32'($signed({{8{sh_o0[23]}},sh_o0}));
       clip[vi][1]<=32'($signed({{8{sh_o1[23]}},sh_o1}));
       clip[vi][2]<=32'($signed({{8{sh_o2[23]}},sh_o2}));
       clip[vi][3]<=32'($signed({{8{sh_o3[23]}},sh_o3}));
       lv[vi]<=sh_o4[19:12];
       if(vi==2'd2) begin
         if(clip_mode) begin done<=1'b1; state<=S_IDLE; end
         else begin vi<=0; state<=S_DINIT; end
       end else begin vi<=vi+1'b1; state<=S_VRUN; end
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
 assign l0=lv[0]; assign l1=lv[1]; assign l2=lv[2];
 assign cx0=clip[0][0]; assign cy0=clip[0][1]; assign cw0=clip[0][3];
 assign cx1=clip[1][0]; assign cy1=clip[1][1]; assign cw1=clip[1][3];
 assign cx2=clip[2][0]; assign cy2=clip[2][1]; assign cw2=clip[2][3];
endmodule
