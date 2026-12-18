// v0.6 fragment pipeline: parameterized RGB565 framebuffer, 16-bit depth,
// interpolated depth/light, perspective-correct texture mapping with nearest
// or bilinear filtering and 4-bit alpha blending. Texels come from an
// external memory port. Untextured and nearest draws use a static
// one-pixel-per-clock path; bilinear uses a multi-cycle back end that pauses
// raster scanout. The framebuffer and depth buffer are each accessed through
// one synchronous read port and one write port so they infer block RAM.
module gpu #(
  parameter integer W=240,
  parameter integer H=160
)(
 input logic clk, reset, start, clear,
 input logic [10:0] ax,ay,bx,by,cx,cy,
 input logic [23:0] color,
 input logic [15:0] depth,
 input logic smooth_en,
 input logic [15:0] depth_b,depth_c,
 input logic [7:0] light_a,light_b,light_c,
 input logic tex_en,
 input logic [17:0] tex_base,
 input logic [3:0] tex_log2,
 input logic tex_wrap,
 input logic tex_bilinear,
 input logic blend_en,
 input logic [3:0] alpha,
 input logic [15:0] uw_a,uw_b,uw_c,vw_a,vw_b,vw_c,
 input logic [7:0] iw_a,iw_b,iw_c,
 input logic xform_en,
 input logic clip_en,
 input logic signed [17:0] m00,m01,m02,m03,m10,m11,m12,m13,
 input logic signed [17:0] m20,m21,m22,m23,m30,m31,m32,m33,
 input logic signed [17:0] v0x,v0y,v0z,v1x,v1y,v1z,v2x,v2y,v2z,
 input logic vsh_en, fsh_en,
 input logic [5:0] vsh_entry, fsh_entry,
 input logic sh_pwe,
 input logic [5:0] sh_paddr,
 input logic [23:0] sh_pdata,
 input logic sh_uwe,
 input logic [4:0] sh_uaddr,
 input logic [23:0] sh_udata,
 output logic tex_req,
 output logic [17:0] tex_addr,
 input logic tex_ok, tex_rsp,
 input logic [15:0] tex_data,
 input logic [10:0] read_x, read_y,
 output wire [15:0] read_pixel,
 output logic busy, done
);
 localparam integer FB=W*H;
 localparam integer AW=$clog2(FB);
 localparam integer FE=33;
 localparam [AW-1:0] WC=AW'(W), LAST=AW'(FB-1);
 localparam [10:0] W11=11'(W), H11=11'(H);
 localparam [2:0] IDLE=0, CHECK=1, TEX=2, SHADE=3, SHADE2=4, WRITE=5, FSH=6;
 logic [15:0] pixels[0:FB-1];
 logic [15:0] zbuf[0:FB-1];
 logic [15:0] fill;
 logic [AW-1:0] cursor;
 logic clearing,drawing,valid,finished,clear_done,draw_done,draining;
 logic [10:0] x,y;
 logic [23:0] rgb;
 logic [2:0] state;

 function automatic [15:0] pack565(input logic [7:0] r,g,b);
   pack565={r[7:3],g[7:2],b[7:3]};
 endfunction
 function automatic [AW-1:0] addr(input logic [10:0] px,py);
   addr=AW'(py)*WC+AW'(px);
 endfunction
 // RGB565 channel expansion to 8 bits by bit replication.
 function automatic [7:0] re(input logic [4:0] v); re={v,v[4:2]}; endfunction
 function automatic [7:0] ge(input logic [5:0] v); ge={v,v[5:4]}; endfunction
 function automatic [7:0] be(input logic [4:0] v); be={v,v[4:2]}; endfunction
 // Exact round-to-nearest channel * intensity / 255.
 function automatic [7:0] shade(input logic [7:0] channel,intensity);
   logic [15:0] t;
   t=channel*intensity+16'd128;
   shade=8'((t+{8'b0,t[15:8]})>>8);
 endfunction
 // Bilinear blend of four 8-bit samples with 8-bit fractional weights.
 function automatic [7:0] bilerp(input logic [7:0] c00,c10,c01,c11, input logic [7:0] fu,fv);
   logic [16:0] top,bot;
   logic [25:0] acc;
   top=17'(c00)*(17'd256-17'(fu))+17'(c10)*17'(fu);
   bot=17'(c01)*(17'd256-17'(fu))+17'(c11)*17'(fu);
   acc=26'(top)*(26'd256-26'(fv))+26'(bot)*26'(fv)+26'd32768;
   bilerp=acc[23:16];
 endfunction
 // 4-bit alpha blend; alpha 15 is fully opaque.
 function automatic [7:0] blend8(input logic [7:0] s,d, input logic [3:0] a);
   logic [4:0] a5;
   logic [12:0] t;
   a5=(a==4'd15)?5'd16:{1'b0,a};
   t=13'(s)*13'(a5)+13'(d)*(13'd16-13'(a5))+13'd8;
   blend8=t[11:4];
 endfunction
 function automatic [7:0] wcoord(input logic [8:0] c,input logic [7:0] mask,input logic rep);
   wcoord=rep ? (c[7:0]&mask) : (c>{1'b0,mask} ? mask : c[7:0]);
 endfunction

 // ---- raster core -------------------------------------------------------
 logic [23:0] wa,wb,wc,area2;
 logic advance;
 // optional hardware vertex transform before rasterisation
 logic xf_start, xf_wait, xf_busy, xf_done;
 logic [10:0] xv0,yv0,xv1,yv1,xv2,yv2;
 logic [7:0] xl0,xl1,xl2;
 logic signed [31:0] xc0,yc0,wc0,xc1,yc1,wc1,xc2,yc2,wc2;
 logic clip_on_r, clip_start_r, clip_busy, clip_done;
 logic [3:0] clip_ntri, ctri, ck;
 logic [11:0][383:0] clip_otri;
 localparam [1:0] C_IDLE=0, C_LAUNCH=2, C_RUN=3;
 logic [1:0] cstate;
 logic [10:0] tvx0,tvy0,tvx1,tvy1,tvx2,tvy2;
 clip #(.W(W),.H(H)) cl(.clk,.reset,.start(clip_start_r),
   .x0(xc0),.y0(yc0),.w0(wc0),.x1(xc1),.y1(yc1),.w1(wc1),.x2(xc2),.y2(yc2),.w2(wc2),
   .a0({{8'b0,la},za,{8'b0,ia},va,ua}),
   .a1({{8'b0,lb},zb,{8'b0,ib},vb,ub}),
   .a2({{8'b0,lc},zc,{8'b0,ic},vc,uc}),
   .o_tri(clip_otri),.ntri(clip_ntri),.busy(clip_busy),.done(clip_done));
 wire [3:0] lk=(cstate==C_RUN)?(ck+1'b1):4'd0;
 wire [383:0] ltri=clip_otri[lk];
 xform #(.W(W),.H(H)) xf(.clk,.reset,.start(xf_start),
   .m00,.m01,.m02,.m03,.m10,.m11,.m12,.m13,.m20,.m21,.m22,.m23,.m30,.m31,.m32,.m33,
   .v0x,.v0y,.v0z,.v1x,.v1y,.v1z,.v2x,.v2y,.v2z,
   .sh_en(vsh_en),.v_entry(vsh_entry),.clip_mode(clip_en),
   .sh_pwe,.sh_paddr,.sh_pdata,.sh_uwe,.sh_uaddr,.sh_udata,
   .x0(xv0),.y0(yv0),.x1(xv1),.y1(yv1),.x2(xv2),.y2(yv2),
   .l0(xl0),.l1(xl1),.l2(xl2),
   .cx0(xc0),.cy0(yc0),.cw0(wc0),.cx1(xc1),.cy1(yc1),.cw1(wc1),.cx2(xc2),.cy2(yc2),.cw2(wc2),
   .busy(xf_busy),.done(xf_done));
 wire cmd_take=start && !busy && !clear;
 wire xf_go=xf_wait && xf_done;
 wire raster_start=clip_on_r ? (cstate==C_LAUNCH) : (xf_wait ? xf_go : (cmd_take && !xform_en));
 assign xf_start=cmd_take && xform_en;
 raster core(.clk,.reset,.start(raster_start),.ready(advance),
   .wa,.wb,.wc,.area2,
   .ax(clip_on_r?tvx0:(xf_wait?xv0:ax)),.ay(clip_on_r?tvy0:(xf_wait?yv0:ay)),
   .bx(clip_on_r?tvx1:(xf_wait?xv1:bx)),.by(clip_on_r?tvy1:(xf_wait?yv1:by)),
   .cx(clip_on_r?tvx2:(xf_wait?xv2:cx)),.cy(clip_on_r?tvy2:(xf_wait?yv2:cy)),
   .color,.busy(drawing),.valid,.done(finished),.x,.y,.rgb);
 wire sample_valid=valid && x<W11 && y<H11;
 wire [23:0] iwa={24{sample_valid}}&wa, iwb={24{sample_valid}}&wb, iwc={24{sample_valid}}&wc;

 // ---- command latches ---------------------------------------------------
 logic [15:0] za,zb,zc;
 logic [7:0] la,lb,lc;
 logic [15:0] ua,ub,uc,va,vb,vc;
 logic [7:0] ia,ib,ic;
 logic [17:0] tex_base_r;
 logic [3:0] tex_log2_r,alpha_r;
 logic wrap_r,bil_r,tex_en_r,blend_r;
 logic [23:0] color_r;

 // ---- interpolators (17 cycle latency each) -----------------------------
 wire [15:0] qz,ql,qu,qv,qi;
 interp16 iz(.clk,.en(advance),.wa(iwa),.wb(iwb),.wc(iwc),.area2,.a(za),.b(zb),.c(zc),.value(qz));
 interp16 il(.clk,.en(advance),.wa(iwa),.wb(iwb),.wc(iwc),.area2,.a({la,8'b0}),.b({lb,8'b0}),.c({lc,8'b0}),.value(ql));
 interp16 iu(.clk,.en(advance),.wa(iwa),.wb(iwb),.wc(iwc),.area2,.a(ua),.b(ub),.c(uc),.value(qu));
 interp16 iv(.clk,.en(advance),.wa(iwa),.wb(iwb),.wc(iwc),.area2,.a(va),.b(vb),.c(vc),.value(qv));
 interp16 ii(.clk,.en(advance),.wa(iwa),.wb(iwb),.wc(iwc),.area2,.a({ia,8'b0}),.b({ib,8'b0}),.c({ic,8'b0}),.value(qi));

 // ---- perspective divide: U = (Nu << 8) / D, V likewise -----------------
 wire [15:0] u_out,v_out;
 uvdiv du(.clk,.en(advance),.num({qu,8'b0}),.den(qi[15:8]),.quot(u_out));
 uvdiv dv(.clk,.en(advance),.num({qv,8'b0}),.den(qi[15:8]),.quot(v_out));

 // ---- pipeline alignment ------------------------------------------------
 logic [FE:0] vpipe;
 logic [10:0] xd[0:FE],yd[0:FE];
 logic [15:0] z_d[0:16];
 logic [7:0] l_d[0:16];

 // ---- back end state ----------------------------------------------------
 logic [10:0] px,py;
 logic [15:0] pz,old_z,old_c;
 logic [7:0] plight;
 logic [15:0] pu,pv;
 logic [AW-1:0] paddr;
 logic [15:0] texel[0:3];
 logic [2:0] req_idx,rx_cnt;
 wire [2:0] nreq=bil_r?3'd4:3'd1;
 logic [7:0] src_r,src_g,src_b;
 logic [7:0] fsh_r,fsh_g,fsh_b;

 // fast path: untextured or nearest draws flow one pixel per clock.
 // Stage R holds the synchronous pixel/depth read and its metadata; two
 // slots carry it alongside the fixed-latency texel response; then the
 // write stage commits through the shared write port.
 logic a_v;
 logic [10:0] a_x,a_y;
 logic [15:0] a_z;
 logic [7:0] a_l;
 logic [1:0] fs_v;
 logic [10:0] fs_x[0:1],fs_y[0:1];
 logic [15:0] fs_z[0:1],fs_oz[0:1],fs_oc[0:1];
 logic [7:0] fs_l[0:1];
 logic w_valid,w_pass;
 logic [AW-1:0] w_addr;
 logic [15:0] w_color,w_z;

 // pipelined bilinear back end (fragment shader disabled): depth check and
 // the next pixel's four texel requests overlap the previous pixel's
 // responses, filter, shade and write.
 wire pipe_mode=!fsh_en_r&&tex_en_r&&bil_r;
 localparam integer CD=4;
 logic pc_valid;
 logic [15:0] pc_pz;
 logic [7:0] pc_light,pc_uf,pc_vf;
 logic [8:0] pc_u0,pc_v0;
 logic [AW-1:0] pc_paddr;
 logic rq_active;
 logic [2:0] rq_idx,rsp_cnt;
 logic [8:0] rq_u0,rq_v0;
 logic sreq_v;
 logic [17:0] sreq_addr;
 logic [1:0] ctx_head,ctx_tail;
 logic [2:0] ctx_count;
 logic [7:0] ctx_uf[0:CD-1],ctx_vf[0:CD-1];
 logic [15:0] ctx_pz[0:CD-1];
 logic [7:0] ctx_light[0:CD-1];
 logic [AW-1:0] ctx_paddr[0:CD-1];
 logic [15:0] ctx_oldc[0:CD-1];
 logic cf_v;
 logic [7:0] cf_uf,cf_vf,cf_light;
 logic [15:0] cf_pz,cf_oldc;
 logic [AW-1:0] cf_paddr;
 logic sh_v;
 logic [7:0] sh_r,sh_g,sh_b,sh_light;
 logic [15:0] sh_pz,sh_oldc;
 logic [AW-1:0] sh_px_addr;
 logic wr_v;
 logic [7:0] wr_sr,wr_sg,wr_sb;
 logic [15:0] wr_pz,wr_oldc;
 logic [AW-1:0] wr_paddr;

 // texture address for the slow request slot
 wire [8:0] mask9=(9'd1<<tex_log2_r)-9'd1;
 wire [8:0] u0w={1'b0,pu[15:8]},u1w=u0w+9'd1;
 wire [8:0] v0w={1'b0,pv[15:8]},v1w=v0w+9'd1;
 wire [7:0] uco=wcoord(req_idx[0]?u1w:u0w,mask9[7:0],wrap_r);
 wire [7:0] vco=wcoord(req_idx[1]?v1w:v0w,mask9[7:0],wrap_r);
 // nearest address from the front-end output
 wire [8:0] fmask9=(9'd1<<tex_log2_r)-9'd1;
 wire [7:0] fuc=wcoord({1'b0,u_out[15:8]},fmask9[7:0],wrap_r);
 wire [7:0] fvc=wcoord({1'b0,v_out[15:8]},fmask9[7:0],wrap_r);
 wire [17:0] fast_addr=tex_base_r+({10'd0,fvc}<<tex_log2_r)+{10'd0,fuc};
 wire fast_mode=!fsh_en_r&&(!tex_en_r||!bil_r);
 wire [8:0] rq_u1=rq_u0+9'd1,rq_v1=rq_v0+9'd1;
 wire [7:0] rq_uco=wcoord(rq_idx[0]?rq_u1:rq_u0,mask9[7:0],wrap_r);
 wire [7:0] rq_vco=wcoord(rq_idx[1]?rq_v1:rq_v0,mask9[7:0],wrap_r);
 wire [17:0] sreq_addr_comb=tex_base_r+({10'd0,rq_vco}<<tex_log2_r)+{10'd0,rq_uco};
 assign tex_req=fast_mode ? (tex_en_r && vpipe[FE]) : (pipe_mode ? sreq_v : ((state==TEX) && (req_idx<nreq)));
 assign tex_addr=fast_mode ? fast_addr : (pipe_mode ? sreq_addr : tex_base_r+({10'd0,vco}<<tex_log2_r)+{10'd0,uco});

 // slow path sampled texture color (RGB565 expanded to 8 bits per channel)
 wire [7:0] t0r=re(texel[0][15:11]),t0g=ge(texel[0][10:5]),t0b=be(texel[0][4:0]);
 wire [7:0] t1r=re(texel[1][15:11]),t1g=ge(texel[1][10:5]),t1b=be(texel[1][4:0]);
 wire [7:0] t2r=re(texel[2][15:11]),t2g=ge(texel[2][10:5]),t2b=be(texel[2][4:0]);
 wire [7:0] t3r=re(texel[3][15:11]),t3g=ge(texel[3][10:5]),t3b=be(texel[3][4:0]);
 wire [7:0] fr=bil_r?bilerp(t0r,t1r,t2r,t3r,pu[7:0],pv[7:0]):t0r;
 wire [7:0] fg=bil_r?bilerp(t0g,t1g,t2g,t3g,pu[7:0],pv[7:0]):t0g;
 wire [7:0] fb=bil_r?bilerp(t0b,t1b,t2b,t3b,pu[7:0],pv[7:0]):t0b;
 wire [7:0] cr=tex_en_r?fr:color_r[23:16];
 wire [7:0] cg=tex_en_r?fg:color_r[15:8];
 wire [7:0] cb=tex_en_r?fb:color_r[7:0];

 // slow depth test, blend and pack
 wire pass=pz<=old_z;
 wire [7:0] nr=blend_r?blend8(src_r,re(old_c[15:11]),alpha_r):src_r;
 wire [7:0] ng=blend_r?blend8(src_g,ge(old_c[10:5]),alpha_r):src_g;
 wire [7:0] nb=blend_r?blend8(src_b,be(old_c[4:0]),alpha_r):src_b;
 wire [15:0] out565=pack565(nr,ng,nb);
 // pipelined bilinear filter, blend and pack
 wire [7:0] pfr=bilerp(t0r,t1r,t2r,t3r,cf_uf,cf_vf);
 wire [7:0] pfg=bilerp(t0g,t1g,t2g,t3g,cf_uf,cf_vf);
 wire [7:0] pfb=bilerp(t0b,t1b,t2b,t3b,cf_uf,cf_vf);
 wire [7:0] pnr=blend_r?blend8(wr_sr,re(wr_oldc[15:11]),alpha_r):wr_sr;
 wire [7:0] png=blend_r?blend8(wr_sg,ge(wr_oldc[10:5]),alpha_r):wr_sg;
 wire [7:0] pnb=blend_r?blend8(wr_sb,be(wr_oldc[4:0]),alpha_r):wr_sb;
 wire [15:0] pipe_out565=pack565(pnr,png,pnb);

 // fast path result, combined with the texel response aligned to slot 1
 wire [7:0] fk_r=re(tex_data[15:11]),fk_g=ge(tex_data[10:5]),fk_b=be(tex_data[4:0]);
 wire [7:0] fc_r=tex_en_r?fk_r:color_r[23:16];
 wire [7:0] fc_g=tex_en_r?fk_g:color_r[15:8];
 wire [7:0] fc_b=tex_en_r?fk_b:color_r[7:0];
 wire [7:0] fl_r=shade(fc_r,fs_l[1]);
 wire [7:0] fl_g=shade(fc_g,fs_l[1]);
 wire [7:0] fl_b=shade(fc_b,fs_l[1]);
 wire [7:0] fbl_r=blend_r?blend8(fl_r,re(fs_oc[1][15:11]),alpha_r):fl_r;
 wire [7:0] fbl_g=blend_r?blend8(fl_g,ge(fs_oc[1][10:5]),alpha_r):fl_g;
 wire [7:0] fbl_b=blend_r?blend8(fl_b,be(fs_oc[1][4:0]),alpha_r):fl_b;
 wire [15:0] fast_out=pack565(fbl_r,fbl_g,fbl_b);
 wire fast_pass=fs_z[1]<=fs_oz[1];

 // fragment shader core (v0.8): runs the fragment program on the filtered
 // colour and interpolated light. R0 = light Q12.12, R1..R3 = R,G,B,
 // R8..R10 hold the output channels (taken from bits 19:12).
 logic fsh_en_r, vsh_en_r;
 logic [5:0] fsh_entry_r;
 wire signed [23:0] f_in0=$signed({4'b0,plight,12'b0});
 wire signed [23:0] f_in1=$signed({4'b0,cr,12'b0});
 wire signed [23:0] f_in2=$signed({4'b0,cg,12'b0});
 wire signed [23:0] f_in3=$signed({4'b0,cb,12'b0});
 wire signed [23:0] f_o0,f_o1,f_o2,f_o3,f_o4;
 wire f_busy,f_done;
 shader_core fs(.clk,.reset,
   .pwe(sh_pwe),.paddr(sh_paddr),.pdata(sh_pdata),
   .uwe(sh_uwe),.uaddr(sh_uaddr),.udata(sh_udata),
   .start((state==FSH) && !f_busy && !f_done),.entry(fsh_entry_r),
   .in0(f_in0),.in1(f_in1),.in2(f_in2),.in3(f_in3),
   .o0(f_o0),.o1(f_o1),.o2(f_o2),.o3(f_o3),.o4(f_o4),
   .busy(f_busy),.done(f_done));

 // ---- shared memory ports -----------------------------------------------
 wire [AW-1:0] daddr=addr(xd[FE],yd[FE]);
 wire [AW-1:0] raddr=busy?daddr:addr(read_x,read_y);
 logic [15:0] rpix,rz;
 wire pc_pass=pc_pz<=rz;
 wire rq_last=rq_active&&(rq_idx==3'd3);
 wire pipe_rq_load=pipe_mode&&pc_valid&&pc_pass&&(ctx_count<3'd4)&&(!rq_active||rq_last);
 wire pipe_ctx_pop=pipe_mode&&tex_rsp&&(ctx_count!=3'd0)&&(rsp_cnt==3'd3);
 wire pipe_busy=pc_valid||rq_active||(ctx_count!=3'd0)||cf_v||sh_v||wr_v||(rsp_cnt!=3'd0)||sreq_v;
 wire do_clear=clearing;
 wire do_slow=(state==WRITE) && pass;
 wire do_pipe=wr_v;
 wire do_fast=w_valid && w_pass;
 wire we=!reset && (do_clear||do_pipe||do_slow||do_fast);
 wire [AW-1:0] waddr=do_clear?cursor:(do_pipe?wr_paddr:(do_slow?paddr:w_addr));
 wire [15:0] wdata=do_clear?fill:(do_pipe?pipe_out565:(do_slow?out565:w_color));
 wire [15:0] wdepth=do_clear?16'hffff:(do_pipe?wr_pz:(do_slow?pz:w_z));
 assign read_pixel=(!busy && read_x<W11 && read_y<H11)?rpix:16'd0;

 assign busy=clearing||drawing||finished||draining||(|vpipe)||(state!=IDLE)||a_v||(|fs_v)||w_valid||pipe_busy||xf_wait||xf_busy||clip_on_r||clip_start_r||clip_busy||(cstate!=C_IDLE);
 assign done=clear_done||draw_done;
 assign advance=fast_mode?1'b1:(pipe_mode?!pc_valid:(state==IDLE));

 always_ff @(posedge clk) begin
   clear_done<=0; draw_done<=0;
   if(reset) begin
     clearing<=0; state<=IDLE; draining<=0; vpipe<=0; a_v<=0; fs_v<=0; w_valid<=0; xf_wait<=0; fsh_en_r<=0; fsh_entry_r<=0; vsh_en_r<=0; clip_on_r<=0; clip_start_r<=0; cstate<=C_IDLE; ctri<=0; ck<=0;
     pc_valid<=0; pc_pz<=0; pc_light<=0; pc_paddr<=0; pc_u0<=0; pc_v0<=0; pc_uf<=0; pc_vf<=0;
     rq_active<=0; rq_idx<=0; rq_u0<=0; rq_v0<=0; sreq_v<=0; sreq_addr<=0;
     ctx_head<=0; ctx_tail<=0; ctx_count<=0; rsp_cnt<=0;
     cf_v<=0; cf_uf<=0; cf_vf<=0; cf_pz<=0; cf_light<=0; cf_paddr<=0; cf_oldc<=0;
     sh_v<=0; sh_r<=0; sh_g<=0; sh_b<=0; sh_pz<=0; sh_light<=0; sh_px_addr<=0; sh_oldc<=0;
     wr_v<=0; wr_sr<=0; wr_sg<=0; wr_sb<=0; wr_pz<=0; wr_oldc<=0; wr_paddr<=0;
   end else begin
     if(start && !busy && clear) begin
       fill<=pack565(color[23:16],color[15:8],color[7:0]); cursor<=0; clearing<=1;
     end else if(clearing) begin
       if(cursor==LAST) begin clearing<=0; clear_done<=1; end
       else cursor<=cursor+1'b1;
     end
     if(cmd_take) begin
       za<=depth; zb<=smooth_en?depth_b:depth; zc<=smooth_en?depth_c:depth;
       la<=smooth_en?light_a:8'd255; lb<=smooth_en?light_b:8'd255; lc<=smooth_en?light_c:8'd255;
       ua<=uw_a; ub<=uw_b; uc<=uw_c; va<=vw_a; vb<=vw_b; vc<=vw_c;
       ia<=iw_a; ib<=iw_b; ic<=iw_c;
       tex_base_r<=tex_base; tex_log2_r<=tex_log2; wrap_r<=tex_wrap; bil_r<=tex_bilinear;
       tex_en_r<=tex_en; blend_r<=blend_en; alpha_r<=alpha; color_r<=color;
       if(xform_en) xf_wait<=1'b1;
       clip_on_r<=clip_en && xform_en;
       fsh_en_r<=fsh_en; fsh_entry_r<=fsh_entry; vsh_en_r<=vsh_en;
     end
     if(xf_go) xf_wait<=1'b0;
     if(xf_go && vsh_en_r) begin la<=xl0; lb<=xl1; lc<=xl2; end
     clip_start_r<=1'b0;
     if(xf_go && clip_on_r) clip_start_r<=1'b1;
     case(cstate)
       C_IDLE: if(clip_done) begin
         ctri<=clip_ntri; ck<=0;
         if(clip_ntri==0) begin draw_done<=1'b1; clip_on_r<=1'b0; end
         else begin
         ua<=ltri[48 +:16]; va<=ltri[64 +:16]; ia<=ltri[80 +:8]; za<=ltri[96 +:16]; la<=ltri[112 +:8]; tvx0<=ltri[24 +:11]; tvy0<=ltri[0 +:11];
         ub<=ltri[176 +:16]; vb<=ltri[192 +:16]; ib<=ltri[208 +:8]; zb<=ltri[224 +:16]; lb<=ltri[240 +:8]; tvx1<=ltri[152 +:11]; tvy1<=ltri[128 +:11];
         uc<=ltri[304 +:16]; vc<=ltri[320 +:16]; ic<=ltri[336 +:8]; zc<=ltri[352 +:16]; lc<=ltri[368 +:8]; tvx2<=ltri[280 +:11]; tvy2<=ltri[256 +:11];
           cstate<=C_LAUNCH;
         end
       end
       C_LAUNCH: cstate<=C_RUN;
       C_RUN: if(!drawing && !finished && !(|vpipe) && !a_v && !(|fs_v) && !w_valid && !pipe_busy && state==IDLE) begin
         if(ck+1'b1 < ctri) begin
           ck<=ck+1'b1;
         ua<=ltri[48 +:16]; va<=ltri[64 +:16]; ia<=ltri[80 +:8]; za<=ltri[96 +:16]; la<=ltri[112 +:8]; tvx0<=ltri[24 +:11]; tvy0<=ltri[0 +:11];
         ub<=ltri[176 +:16]; vb<=ltri[192 +:16]; ib<=ltri[208 +:8]; zb<=ltri[224 +:16]; lb<=ltri[240 +:8]; tvx1<=ltri[152 +:11]; tvy1<=ltri[128 +:11];
         uc<=ltri[304 +:16]; vc<=ltri[320 +:16]; ic<=ltri[336 +:8]; zc<=ltri[352 +:16]; lc<=ltri[368 +:8]; tvx2<=ltri[280 +:11]; tvy2<=ltri[256 +:11];
           cstate<=C_LAUNCH;
         end else begin draw_done<=1'b1; clip_on_r<=1'b0; cstate<=C_IDLE; end
       end
       default: cstate<=C_IDLE;
     endcase

     // single framebuffer / depth write port
     if(we) begin pixels[waddr]<=wdata; zbuf[waddr]<=wdepth; end

     // front-end and fast-path advance
     if(advance) begin
       vpipe[0]<=sample_valid; xd[0]<=x; yd[0]<=y;
       for(int i=1;i<=FE;i++) begin vpipe[i]<=vpipe[i-1]; xd[i]<=xd[i-1]; yd[i]<=yd[i-1]; end
       z_d[0]<=qz; l_d[0]<=ql[15:8];
       for(int i=0;i<16;i++) begin z_d[i+1]<=z_d[i]; l_d[i+1]<=l_d[i]; end
       // synchronous read of the pixel/depth at the front-end output address
       rpix<=pixels[raddr]; rz<=zbuf[raddr];
       // stage R
       a_v<=fast_mode && vpipe[FE];
       a_x<=xd[FE]; a_y<=yd[FE]; a_z<=z_d[16]; a_l<=l_d[16];
       // two fast slots
       fs_v[0]<=a_v && fast_mode;
       fs_x[0]<=a_x; fs_y[0]<=a_y; fs_z[0]<=a_z; fs_l[0]<=a_l;
       fs_oz[0]<=rz; fs_oc[0]<=rpix;
       fs_v[1]<=fs_v[0];
       fs_x[1]<=fs_x[0]; fs_y[1]<=fs_y[0]; fs_z[1]<=fs_z[0]; fs_l[1]<=fs_l[0];
       fs_oz[1]<=fs_oz[0]; fs_oc[1]<=fs_oc[0];
       // write stage
       w_valid<=fs_v[1]; w_addr<=addr(fs_x[1],fs_y[1]);
       w_z<=fs_z[1]; w_color<=fast_out; w_pass<=fast_pass;
     end

     // pipelined bilinear back end: one request per clock, continuous
     // four-request bursts across pixels, overlapped with filter/shade/write.
     sreq_v<=1'b0;
     if(pipe_mode) begin
       cf_v<=1'b0; sh_v<=1'b0; wr_v<=1'b0;
       // accept the next covered pixel from the front end and trigger the
       // synchronous framebuffer/depth read for its address
       if(advance && vpipe[FE]) begin
         pc_valid<=1'b1;
         pc_pz<=z_d[16]; pc_light<=l_d[16];
         pc_paddr<=daddr;
         pc_u0<={1'b0,u_out[15:8]}; pc_v0<={1'b0,v_out[15:8]};
         pc_uf<=u_out[7:0]; pc_vf<=v_out[7:0];
       end
       if(pc_valid && !pc_pass) pc_valid<=1'b0;
       // request engine
       if(rq_active) begin
         sreq_v<=1'b1; sreq_addr<=sreq_addr_comb;
         if(rq_idx==3'd3) begin
           if(pipe_rq_load) begin
             rq_active<=1'b1; rq_idx<=3'd0;
             rq_u0<=pc_u0; rq_v0<=pc_v0;
           end else begin
             rq_active<=1'b0; rq_idx<=3'd0;
           end
         end else rq_idx<=rq_idx+1'b1;
       end else if(pipe_rq_load) begin
         rq_active<=1'b1; rq_idx<=3'd0;
         rq_u0<=pc_u0; rq_v0<=pc_v0;
       end
       if(pipe_rq_load) begin
         ctx_uf[ctx_tail]<=pc_uf; ctx_vf[ctx_tail]<=pc_vf;
         ctx_pz[ctx_tail]<=pc_pz; ctx_light[ctx_tail]<=pc_light;
         ctx_paddr[ctx_tail]<=pc_paddr; ctx_oldc[ctx_tail]<=rpix;
         ctx_tail<=ctx_tail+2'd1;
         pc_valid<=1'b0;
       end
       // response capture and context handoff on the fourth texel
       if(tex_rsp && ctx_count!=3'd0) begin
         texel[rsp_cnt[1:0]]<=tex_data;
         if(rsp_cnt==3'd3) rsp_cnt<=3'd0;
         else rsp_cnt<=rsp_cnt+3'd1;
       end
       if(pipe_ctx_pop) begin
         ctx_head<=ctx_head+2'd1;
         cf_v<=1'b1;
         cf_uf<=ctx_uf[ctx_head]; cf_vf<=ctx_vf[ctx_head];
         cf_pz<=ctx_pz[ctx_head]; cf_light<=ctx_light[ctx_head];
         cf_paddr<=ctx_paddr[ctx_head]; cf_oldc<=ctx_oldc[ctx_head];
       end
       case({pipe_rq_load,pipe_ctx_pop})
         2'b10: ctx_count<=ctx_count+3'd1;
         2'b01: ctx_count<=ctx_count-3'd1;
         default: ;
       endcase
       // filter, shade, blend/write pipeline
       if(cf_v) begin
         sh_r<=pfr; sh_g<=pfg; sh_b<=pfb;
         sh_pz<=cf_pz; sh_light<=cf_light; sh_px_addr<=cf_paddr; sh_oldc<=cf_oldc;
         sh_v<=1'b1;
       end
       if(sh_v) begin
         wr_sr<=shade(sh_r,sh_light); wr_sg<=shade(sh_g,sh_light); wr_sb<=shade(sh_b,sh_light);
         wr_pz<=sh_pz; wr_oldc<=sh_oldc; wr_paddr<=sh_px_addr;
         wr_v<=1'b1;
       end
     end else begin
       pc_valid<=1'b0; rq_active<=1'b0; rq_idx<=3'd0;
       ctx_count<=3'd0; ctx_head<=2'd0; ctx_tail<=2'd0; rsp_cnt<=3'd0;
       cf_v<=1'b0; sh_v<=1'b0; wr_v<=1'b0;
     end

     // slow back end (fragment shader path, legacy)
     case(state)
       IDLE: if(vpipe[FE] && !fast_mode && !pipe_mode) begin
         px<=xd[FE]; py<=yd[FE]; pz<=z_d[16]; plight<=l_d[16];
         pu<=u_out; pv<=v_out;
         paddr<=daddr;
         state<=CHECK;
       end
       // Early depth rejection: rz holds this pixel's old depth from the
       // synchronous read issued on the accept edge. A failing pixel skips
       // all texel requests and shading.
       CHECK: begin
         old_z<=rz; old_c<=rpix;
         if(pz<=rz) begin
           if(tex_en_r) begin req_idx<=0; rx_cnt<=0; state<=TEX; end
           else state<=FSH;
         end else state<=IDLE;
       end
       TEX: begin
         if(tex_req && tex_ok) req_idx<=req_idx+1'b1;
         if(tex_rsp) begin
           texel[rx_cnt[1:0]]<=tex_data;
           rx_cnt<=rx_cnt+1'b1;
           if(rx_cnt+3'd1==nreq) state<=fsh_en_r?FSH:SHADE;
         end
       end
       // Split filtering and light modulation so the bilerp multipliers
       // and the shade multipliers are not in one clock path.
       SHADE: begin
         fsh_r<=cr; fsh_g<=cg; fsh_b<=cb;
         state<=SHADE2;
       end
       SHADE2: begin
         src_r<=shade(fsh_r,plight); src_g<=shade(fsh_g,plight); src_b<=shade(fsh_b,plight);
         state<=WRITE;
       end
       FSH: if(f_done) begin
         src_r<=f_o0[19:12]; src_g<=f_o1[19:12]; src_b<=f_o2[19:12];
         state<=WRITE;
       end
       WRITE: state<=IDLE;
       default: state<=IDLE;
     endcase

     if(!clip_on_r) begin
       if(finished) draining<=1;
       if(draining && state==IDLE && !(|vpipe) && !a_v && !(|fs_v) && !w_valid && !pipe_busy) begin draw_done<=1; draining<=0; end
     end
   end
 end
endmodule

// Interpolates one 16-bit attribute over a covered pixel from the three
// vertex values and the raster's unsigned weights. Seventeen register
// stages: one weighted-sum stage and sixteen restoring-division stages.
// For covered pixels sum <= area2 * 65535 < 2^37.
module interp16(
 input logic clk, en,
 input logic [23:0] wa,wb,wc,area2,
 input logic [15:0] a,b,c,
 output logic [15:0] value
);
 localparam integer SB=40;
 logic [SB-1:0] rem[0:16];
 logic [15:0] q[0:16];
 always_ff @(posedge clk) if(en) begin
   rem[0]<=wa*a+wb*b+wc*c; q[0]<=0;
 end
 for(genvar i=0;i<16;i++) begin : div
   wire [SB-1:0] trial={16'b0,area2}<<(15-i);
   wire take=rem[i]>=trial;
   always_ff @(posedge clk) if(en) begin
     rem[i+1]<=take?rem[i]-trial:rem[i];
     q[i+1]<={q[i][14:0],take};
   end
 end
 assign value=q[16];
endmodule

// Divides a 24-bit unsigned value by an 8-bit divisor, 16 quotient bits.
// Seventeen register stages. A zero divisor returns zero.
module uvdiv(
 input logic clk, en,
 input logic [23:0] num,
 input logic [7:0] den,
 output logic [15:0] quot
);
 logic [23:0] rem[0:16];
 logic [15:0] q[0:16];
 logic [7:0] dd[0:16];
 always_ff @(posedge clk) if(en) begin rem[0]<=num; q[0]<=0; dd[0]<=den; end
 for(genvar i=0;i<16;i++) begin : div
   wire [23:0] trial={16'b0,dd[i]}<<(15-i);
   wire take=rem[i]>=trial;
   always_ff @(posedge clk) if(en) begin
     rem[i+1]<=take?rem[i]-trial:rem[i];
     q[i+1]<={q[i][14:0],take};
     dd[i+1]<=dd[i];
   end
 end
 assign quot=dd[16]==8'd0 ? 16'd0 : q[16];
endmodule
