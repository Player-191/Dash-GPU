// Pin-efficient register-bus wrapper for the Dash-GPU core (virtual fit and
// board integration). 32-bit register bank: control, colour, texture, three
// screen vertex sets, matrix (0x50..0x5F), object vertices (0x60..0x68),
// shader program upload (0x70 index, 0x74 data auto-increment), uniform
// upload (0x78 index, 0x7C data), read/status. CTRL bit 0 starts a command;
// bit 7 = vertex transform, bit 16 = vertex shader, bits 23:18 vertex entry,
// bit 17 = fragment shader, bits 29:24 fragment entry.
module dash_host(
 input logic clk, reset,
 input logic wr, rd,
 input logic [6:0] addr,
 input logic [31:0] wdata,
 output logic [31:0] rdata,
 output logic [17:0] tex_addr,
 output logic tex_req,
 input logic tex_ok, tex_rsp,
 input logic [15:0] tex_data,
 output logic busy, done
);
 logic [9:0] vx[0:2], vy[0:2];
 logic [15:0] vz[0:2];
 logic [7:0] vl[0:2];
 logic [15:0] uw[0:2], vw[0:2];
 logic [7:0] iw[0:2];
 logic [17:0] mreg[0:15];
 logic [17:0] oreg[0:8];
 logic [23:0] color_r;
 logic [17:0] texbase_r;
 logic [3:0] alpha_r, texlog2_r;
 logic clear_r, smooth_r, texen_r, wrap_r, bil_r, blend_r, xform_r, clip_r;
 logic start_r, done_sticky;
 logic [9:0] rdx, rdy;
 logic [15:0] read_pixel_w;
 logic [5:0] shptr, vsh_entry_r, fsh_entry_r;
 logic [4:0] shidx;
 logic vsh_r, fsh_r;
 wire sh_pwe = wr && (addr==7'h74);
 wire [5:0] sh_paddr = shptr;
 wire [23:0] sh_pdata = wdata[23:0];
 wire sh_uwe = wr && (addr==7'h7C);
 wire [4:0] sh_uaddr = shidx;
 wire [23:0] sh_udata = wdata[23:0];

 gpu #(.W(240),.H(160)) core(
   .clk,.reset,
   .start(start_r),.clear(clear_r),
   .ax({1'b0,vx[0]}),.ay({1'b0,vy[0]}),.bx({1'b0,vx[1]}),.by({1'b0,vy[1]}),
   .cx({1'b0,vx[2]}),.cy({1'b0,vy[2]}),
   .color(color_r),
   .depth(vz[0]),
   .smooth_en(smooth_r),
   .depth_b(vz[1]),.depth_c(vz[2]),
   .light_a(vl[0]),.light_b(vl[1]),.light_c(vl[2]),
   .tex_en(texen_r),
   .tex_base(texbase_r),.tex_log2(texlog2_r),
   .tex_wrap(wrap_r),.tex_bilinear(bil_r),
   .blend_en(blend_r),.alpha(alpha_r),
   .uw_a(uw[0]),.uw_b(uw[1]),.uw_c(uw[2]),
   .vw_a(vw[0]),.vw_b(vw[1]),.vw_c(vw[2]),
   .iw_a(iw[0]),.iw_b(iw[1]),.iw_c(iw[2]),
   .xform_en(xform_r),.clip_en(clip_r),
   .m00(mreg[0]),.m01(mreg[1]),.m02(mreg[2]),.m03(mreg[3]),
   .m10(mreg[4]),.m11(mreg[5]),.m12(mreg[6]),.m13(mreg[7]),
   .m20(mreg[8]),.m21(mreg[9]),.m22(mreg[10]),.m23(mreg[11]),
   .m30(mreg[12]),.m31(mreg[13]),.m32(mreg[14]),.m33(mreg[15]),
   .v0x(oreg[0]),.v0y(oreg[1]),.v0z(oreg[2]),
   .v1x(oreg[3]),.v1y(oreg[4]),.v1z(oreg[5]),
   .v2x(oreg[6]),.v2y(oreg[7]),.v2z(oreg[8]),
   .vsh_en(vsh_r),.fsh_en(fsh_r),
   .vsh_entry(vsh_entry_r),.fsh_entry(fsh_entry_r),
   .sh_pwe(sh_pwe),.sh_paddr(sh_paddr),.sh_pdata(sh_pdata),
   .sh_uwe(sh_uwe),.sh_uaddr(sh_uaddr),.sh_udata(sh_udata),
   .tex_req,.tex_addr,.tex_ok,.tex_rsp,.tex_data,
   .read_x({1'b0,rdx}),.read_y({1'b0,rdy}),
   .read_pixel(read_pixel_w),
   .busy,.done
 );

 always_ff @(posedge clk) begin
   start_r<=1'b0;
   if(reset) begin
     done_sticky<=0; clear_r<=0; smooth_r<=0; texen_r<=0; wrap_r<=0; bil_r<=0; blend_r<=0;
     xform_r<=0; clip_r<=0; alpha_r<=4'd15; texlog2_r<=0; texbase_r<=0; color_r<=0; rdx<=0; rdy<=0;
     shptr<=0; shidx<=0; vsh_r<=0; fsh_r<=0; vsh_entry_r<=0; fsh_entry_r<=0;
   end else begin
     if(done) done_sticky<=1'b1;
     if(wr) begin
       case(addr)
         7'h00: begin
           clear_r<=wdata[1]; smooth_r<=wdata[2]; texen_r<=wdata[3];
           wrap_r<=wdata[4]; bil_r<=wdata[5]; blend_r<=wdata[6]; xform_r<=wdata[7];
           alpha_r<=wdata[11:8]; texlog2_r<=wdata[15:12];
           vsh_r<=wdata[16]; fsh_r<=wdata[17];
           vsh_entry_r<=wdata[23:18]; fsh_entry_r<=wdata[29:24]; clip_r<=wdata[31];
           if(wdata[0]) begin start_r<=1'b1; done_sticky<=1'b0; end
         end
         7'h04: color_r<=wdata[23:0];
         7'h08: texbase_r<=wdata[17:0];
         7'h10: begin vx[0]<=wdata[9:0]; vy[0]<=wdata[19:10]; end
         7'h14: begin vz[0]<=wdata[15:0]; vl[0]<=wdata[23:16]; end
         7'h18: begin uw[0]<=wdata[15:0]; vw[0]<=wdata[31:16]; end
         7'h1C: iw[0]<=wdata[7:0];
         7'h20: begin vx[1]<=wdata[9:0]; vy[1]<=wdata[19:10]; end
         7'h24: begin vz[1]<=wdata[15:0]; vl[1]<=wdata[23:16]; end
         7'h28: begin uw[1]<=wdata[15:0]; vw[1]<=wdata[31:16]; end
         7'h2C: iw[1]<=wdata[7:0];
         7'h30: begin vx[2]<=wdata[9:0]; vy[2]<=wdata[19:10]; end
         7'h34: begin vz[2]<=wdata[15:0]; vl[2]<=wdata[23:16]; end
         7'h38: begin uw[2]<=wdata[15:0]; vw[2]<=wdata[31:16]; end
         7'h3C: iw[2]<=wdata[7:0];
         7'h40: begin rdx<=wdata[9:0]; rdy<=wdata[19:10]; end
         7'h70: shptr<=wdata[5:0];
         7'h74: shptr<=shptr+1'b1;
         7'h78: shidx<=wdata[4:0];
         default: ;
       endcase
       for(int i=0;i<16;i++) if(addr==7'(7'h50+i)) mreg[i]<=wdata[17:0];
       for(int i=0;i<9;i++) if(addr==7'(7'h60+i)) oreg[i]<=wdata[17:0];
     end
   end
 end

 always_comb begin
   case(addr)
     7'h00: rdata={clip_r,1'b0,fsh_entry_r,vsh_entry_r,fsh_r,vsh_r,texlog2_r,alpha_r,xform_r,blend_r,bil_r,wrap_r,texen_r,smooth_r,clear_r,1'b0};
     7'h04: rdata={8'b0,color_r};
     7'h08: rdata={14'b0,texbase_r};
     7'h10: rdata={12'b0,vy[0],vx[0]};
     7'h14: rdata={8'b0,vl[0],vz[0]};
     7'h18: rdata={vw[0],uw[0]};
     7'h1C: rdata={24'b0,iw[0]};
     7'h20: rdata={12'b0,vy[1],vx[1]};
     7'h24: rdata={8'b0,vl[1],vz[1]};
     7'h28: rdata={vw[1],uw[1]};
     7'h2C: rdata={24'b0,iw[1]};
     7'h30: rdata={12'b0,vy[2],vx[2]};
     7'h34: rdata={8'b0,vl[2],vz[2]};
     7'h38: rdata={vw[2],uw[2]};
     7'h3C: rdata={24'b0,iw[2]};
     7'h40: rdata={12'b0,rdy,rdx};
     7'h44: rdata={16'b0,read_pixel_w};
     7'h48: rdata={30'b0,done_sticky,busy};
     7'h70: rdata={26'b0,shptr};
     7'h78: rdata={27'b0,shidx};
     default: rdata=32'd0;
   endcase
   for(int i=0;i<16;i++) if(addr==7'(7'h50+i)) rdata={14'b0,mreg[i]};
   for(int i=0;i<9;i++) if(addr==7'(7'h60+i)) rdata={14'b0,oreg[i]};
 end
endmodule
