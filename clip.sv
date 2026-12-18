/* verilator lint_off WIDTHEXPAND */
/* verilator lint_off WIDTHTRUNC */
/* verilator lint_off UNUSEDSIGNAL */
/* verilator lint_off UNUSEDPARAM */
// v0.8 hardware clipper: clip-space near plane (w >= WMIN), perspective
// project, then screen-space viewport rectangle clip. Attributes are five
// 16-bit fields {light, depth, iw, vw, uw} interpolated with the geometry.
// Up to 12 output triangles per input triangle. Fractions use combinational
// '*' and '/' (area/timing not optimised yet).
module clip #(parameter integer W=240, parameter integer H=160)(
  input logic clk, reset, start,
  input logic signed [31:0] x0,y0,w0,x1,y1,w1,x2,y2,w2,
  input logic [79:0] a0,a1,a2,
  output logic [11:0][383:0] o_tri,
  output logic [3:0] ntri,
  output logic busy, done
);
  localparam signed [31:0] WMIN = 32'sd256;
  // HV = {attr[79:0], X[31:0], Y[31:0], W[31:0]}
  // SV = {attr[79:0], x[23:0] signed, y[23:0] signed}

  function automatic [127:0] proj_sv(input logic [175:0] h);
    logic signed [31:0] X,Y,Wv;
    logic [31:0] mx,my;
    logic [63:0] nx,ny,qx,qy;
    logic signed [63:0] s8x,s8y;
    logic signed [23:0] sx,sy;
    X=h[95:64]; Y=h[63:32]; Wv=h[31:0];
    mx = X[31] ? -X : X;
    my = Y[31] ? -Y : Y;
    nx = {16'b0,mx} * (W*128);
    ny = {16'b0,my} * (H*128);
    qx = (nx + {32'b0, Wv[31:1]}) / Wv;
    qy = (ny + {32'b0, Wv[31:1]}) / Wv;
    s8x = (W*128) + (X[31] ? -$signed(qx) : $signed(qx));
    s8y = (H*128) - (Y[31] ? -$signed(qy) : $signed(qy));
    s8x = (s8x + 64'sd128) >>> 8;
    s8y = (s8y + 64'sd128) >>> 8;
    if(s8x > 64'sd4000000) s8x = 64'sd4000000;
    if(s8x < -64'sd4000000) s8x = -64'sd4000000;
    if(s8y > 64'sd4000000) s8y = 64'sd4000000;
    if(s8y < -64'sd4000000) s8y = -64'sd4000000;
    sx = 24'(s8x);
    sy = 24'(s8y);
    proj_sv = {h[175:96], sx, sy};
  endfunction

  function automatic logic signed [23:0] sv_dist(input logic [127:0] v, input logic [1:0] plane);
    logic signed [23:0] x,y;
    x = v[47:24]; y = v[23:0];
    case(plane)
      2'd0: sv_dist = x;
      2'd1: sv_dist = (W-1)-x;
      2'd2: sv_dist = y;
      default: sv_dist = (H-1)-y;
    endcase
  endfunction

  function automatic [127:0] sv_cross(input logic [127:0] A,B,
      input logic signed [23:0] dA,dB, input logic [1:0] plane);
    logic signed [63:0] den,dx,dy,xn,yn;
    logic [127:0] r;
    den = $signed(dA) - $signed(dB);
    dx = $signed(B[47:24]) - $signed(A[47:24]);
    dy = $signed(B[23:0]) - $signed(A[23:0]);
    xn = $signed(A[47:24]) + ((dx * $signed(dA)) / den);
    yn = $signed(A[23:0]) + ((dy * $signed(dA)) / den);
    if(plane==2'd0) xn = 0;
    if(plane==2'd1) xn = W-1;
    if(plane==2'd2) yn = 0;
    if(plane==2'd3) yn = H-1;
    r[47:24]=xn[23:0]; r[23:0]=yn[23:0];
    for(int k=0;k<5;k++) begin
      logic signed [63:0] dd, val;
      dd = $signed({1'b0,B[48+16*k+:16]}) - $signed({1'b0,A[48+16*k+:16]});
      val = $signed({1'b0,A[48+16*k+:16]}) + ((dd * $signed(dA)) / den);
      r[48+16*k+:16] = val[15:0];
    end
    sv_cross = r;
  endfunction

  function automatic [175:0] hv_cross(input logic [175:0] A,B,
      input logic signed [31:0] dA,dB);
    logic signed [63:0] den,tq,lb;
    logic signed [63:0] AX,AY,BX,BY,BW;
    logic [175:0] r;
    AX=$signed(A[95:64]); AY=$signed(A[63:32]);
    BX=$signed(B[95:64]); BY=$signed(B[63:32]); BW=$signed(B[31:0]);
    den = $signed(dA) - $signed(dB);
    tq = ($signed(dA) * 64'sd65536) / den;
    lb = (tq * BW) / 64'sd256;
    r[95:64] = 32'(AX + (((BX-AX) * tq) >>> 16));
    r[63:32] = 32'(AY + (((BY-AY) * tq) >>> 16));
    r[31:0]  = WMIN;
    for(int k=0;k<5;k++) begin
      logic signed [63:0] da, db, val;
      da = $signed({1'b0,A[96+16*k+:16]});
      db = $signed({1'b0,B[96+16*k+:16]});
      val = da + (((db-da) * lb) >>> 16);
      if(val < 0) val = 0;
      if(val > 65535) val = 65535;
      r[96+16*k+:16] = val[15:0];
    end
    hv_cross = r;
  endfunction

  // clip one SV triangle vs one plane; returns {cnt[2:0], tri1[383:0], tri0[383:0]}
  function automatic [770:0] clip_sv_fn(input logic [383:0] t, input logic [1:0] plane);
    logic [127:0] v[0:2], p[0:3];
    logic signed [23:0] d[0:2];
    logic in[0:2];
    logic [2:0] n;
    logic [2:0] cnt;
    logic [383:0] t0,t1;
    for(int i=0;i<3;i++) begin
      v[i] = t[i*128 +: 128];
      d[i] = sv_dist(v[i],plane);
      in[i] = (d[i] >= 0);
    end
    n = 0;
    for(int i=0;i<3;i++) begin
      int j; j = (i==2) ? 0 : i+1;
      if(in[i]) begin
        p[n] = v[i]; n = n + 1'b1;
        if(!in[j]) begin p[n] = sv_cross(v[i],v[j],d[i],d[j],plane); n = n + 1'b1; end
      end else if(in[j]) begin
        p[n] = sv_cross(v[i],v[j],d[i],d[j],plane); n = n + 1'b1;
      end
    end
    t0 = {p[2],p[1],p[0]};
    t1 = {p[3],p[2],p[0]};
    if(n < 3) cnt = 0;
    else if(n == 3) cnt = 1;
    else cnt = 2;
    clip_sv_fn = {cnt, t1, t0};
  endfunction

  // clip one HV triangle vs w >= WMIN; returns {cnt[2:0], tri1[527:0], tri0[527:0]}
  function automatic [1058:0] clip_hv_fn(input logic [527:0] t);
    logic [175:0] v[0:2], p[0:3];
    logic signed [31:0] d[0:2];
    logic in[0:2];
    logic [2:0] n, cnt;
    logic [527:0] t0,t1;
    for(int i=0;i<3;i++) begin
      v[i] = t[i*176 +: 176];
      d[i] = $signed(v[i][31:0]) - WMIN;
      in[i] = (d[i] >= 0);
    end
    n = 0;
    for(int i=0;i<3;i++) begin
      int j; j = (i==2) ? 0 : i+1;
      if(in[i]) begin
        p[n] = v[i]; n = n + 1'b1;
        if(!in[j]) begin p[n] = hv_cross(v[i],v[j],d[i],d[j]); n = n + 1'b1; end
      end else if(in[j]) begin
        p[n] = hv_cross(v[i],v[j],d[i],d[j]); n = n + 1'b1;
      end
    end
    t0 = {p[2],p[1],p[0]};
    t1 = {p[3],p[2],p[0]};
    if(n < 3) cnt = 0;
    else if(n == 3) cnt = 1;
    else cnt = 2;
    clip_hv_fn = {cnt, t1, t0};
  endfunction

  logic [3:0] st;
  localparam [3:0] S_IDLE=0, S_NEAR=1, S_LOAD=2, S_CLIP=3, S_COPY=4, S_EMIT=5;
  logic [527:0] hin;
  logic [175:0] hout[0:1];
  logic [383:0] ps0, ps1;
  logic [11:0][383:0] lcur, lnext;
  logic [3:0] lc, ln, idx;
  logic [1:0] pi;
  logic [2:0] cc;
  logic [383:0] ct0, ct1;
  wire [1058:0] nres = clip_hv_fn(hin);
  wire [527:0] hn0 = nres[527:0];
  wire [527:0] hn1 = nres[1055:528];
  wire [2:0] hnc = nres[1058:1056];
  wire [383:0] pj0 = {proj_sv(hn0[527:352]), proj_sv(hn0[351:176]), proj_sv(hn0[175:0])};
  wire [383:0] pj1 = {proj_sv(hn1[527:352]), proj_sv(hn1[351:176]), proj_sv(hn1[175:0])};
  wire [770:0] sres = clip_sv_fn(lcur[idx], pi);
  assign ct0 = sres[383:0];
  assign ct1 = sres[767:384];
  assign cc = sres[770:768];

  always_ff @(posedge clk) begin
    done <= 1'b0;
    if(reset) st <= S_IDLE;
    else case(st)
      S_IDLE: if(start) begin
        hin <= {a2,x2,y2,w2, a1,x1,y1,w1, a0,x0,y0,w0};
        st <= S_NEAR;
      end
      S_NEAR: begin
        hout[0] <= hn0;
        hout[1] <= hn1;
        if(hnc==3'd0) begin ntri <= 0; done <= 1'b1; st <= S_IDLE; end
        else begin st <= S_LOAD; end
      end
      S_LOAD: begin
        lcur <= '0;
        lcur[0] <= pj0;
        if(hnc==3'd2) lcur[1] <= pj1;
        lnext <= '0;
        lc <= (hnc==3'd2) ? 4'd2 : 4'd1;
        idx <= 0; ln <= 0; pi <= 0;
        st <= S_CLIP;
      end
      S_CLIP: begin
        if(idx == lc) st <= S_COPY;
        else begin
          if(cc==3'd1) begin lnext[ln] <= ct0; ln <= ln + 1'b1; end
          if(cc==3'd2) begin lnext[ln] <= ct0; lnext[ln+1'b1] <= ct1; ln <= ln + 2'd2; end
          idx <= idx + 1'b1;
          if(idx + 1'b1 == lc) st <= S_COPY;
        end
      end
      S_COPY: begin
        lcur <= lnext;
        lc <= ln;
        idx <= 0; ln <= 0;
        if(pi==2'd3) st <= S_EMIT;
        else begin pi <= pi + 1'b1; st <= S_CLIP; end
      end
      S_EMIT: begin
        o_tri <= lcur;
        ntri <= lc;
        done <= 1'b1;
        st <= S_IDLE;
      end
      default: st <= S_IDLE;
    endcase
  end
  assign busy = (st != S_IDLE);
endmodule

/* verilator lint_on WIDTHTRUNC */
/* verilator lint_on WIDTHEXPAND */
