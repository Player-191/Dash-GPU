// Independent randomized differential fuzz test for Dash-GPU v0.8 (240x160).
//
// Renders random triangles (interior, partially offscreen, far-range,
// degenerate, adversarial geometry) and random fragment-shader programs on
// the RTL (gpu top, W=240 H=160) and compares the full framebuffer bit-exactly
// against a CPU reference written independently from the arithmetic spec:
//   * integer edge weights, top-left fill convention (raw >= bias)
//   * 16-bit interpolators (floor(weighted sum / area2))
//   * 8.8 UV perspective divide, 8-bit 1/w
//   * RGB565 nearest/bilinear sampling, repeat/clamp addressing (16x16/32x32)
//   * shade(channel, light), 4-bit alpha blend, 16-bit depth (qz <= old_z)
//   * fragment shader ISA (MOV/ADD/SUB/MUL/MAD/MIN/MAX/NOP/HALT, Q12.12)
//
// UV divider note: the RTL uvdiv is a 16-stage restoring divider producing a
// 16-bit quotient. When (qu<<8)/D >= 65536 all 16 bits are set, so the
// hardware saturates to 0xFFFF. texture.inc computes the exact quotient and
// tests only its low 16 bits, so the two diverge once the quotient exceeds
// 16 bits. The main reference models the 16-bit hardware divider
// (SAT_UV=1); "Vgpu repro" shows the divergence with exact texture.inc math.
//
// Usage: Vgpu [cases=200] [seed=20261218] [only_case=-1]
//        Vgpu repro
//   only_case >= 0 regenerates and runs a single case (same seed/cases).
#include "Vgpu.h"
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>
#include <deque>
#include <algorithm>
#include <random>
#include <tuple>

static constexpr int W = 240, H = 160, NPIX = W * H;

// ---------------------------------------------------------------------------
// RTL harness (external texture memory model: in-order, fixed 4-tick latency)
// ---------------------------------------------------------------------------
static Vgpu g;

struct TexMem {
  std::vector<uint16_t> mem;
  struct Pend { long long due; uint16_t d; };
  std::deque<Pend> q;
  long long cycle = 0;
  int latency = 4;
  TexMem() : mem(1 << 18, 0) {}
  void load(int base, const std::vector<uint16_t>& tex) {
    for (size_t i = 0; i < tex.size(); i++) mem[(base + (int)i) & ((1 << 18) - 1)] = tex[i];
  }
  void begin(Vgpu& d) {
    d.tex_ok = 1;
    if (!q.empty() && q.front().due == cycle) {
      d.tex_rsp = 1; d.tex_data = q.front().d; q.pop_front();
    } else { d.tex_rsp = 0; d.tex_data = 0; }
  }
  void end(Vgpu& d) {
    if (d.tex_req && d.tex_ok) q.push_back({cycle + latency, mem[d.tex_addr & ((1 << 18) - 1)]});
    cycle++;
  }
};
static TexMem tm;

static void tick() {
  tm.begin(g);
  g.clk = 1; g.eval();
  g.clk = 0; g.eval();
  tm.end(g);
}

static int readpx(int x, int y) {
  g.read_x = (uint16_t)x; g.read_y = (uint16_t)y;
  tick();
  return g.read_pixel;
}

// ---------------------------------------------------------------------------
// CPU reference: arithmetic spec
// ---------------------------------------------------------------------------
static bool g_sat_uv = true;
static long long stat_covered = 0, stat_ref_px = 0;
static long long stat_uv_sat_px = 0, stat_cases_uv_sat = 0;
static long long stat_ref_cov_err = 0, stat_ref_wsum_err = 0;
static long long stat_draws = 0;
static long long stat_tex_off = 0, stat_tex_near = 0, stat_tex_bil = 0;
static long long stat_wrap = 0, stat_clamp = 0, stat_log2_4 = 0, stat_log2_5 = 0;
static long long stat_blend_off = 0, stat_blend_on = 0, stat_alpha0 = 0, stat_alpha15 = 0;
static long long stat_smooth0 = 0, stat_smooth1 = 0, stat_shader = 0;
static long long stat_kind[6] = {0, 0, 0, 0, 0, 0};

static inline int pack565(int r, int g_, int b) {
  return ((r >> 3) << 11) | ((g_ >> 2) << 5) | (b >> 3);
}
static inline int exp5(int v) { return (v << 3) | (v >> 2); }
static inline int exp6(int v) { return (v << 2) | (v >> 4); }
static inline int shade8(int ch, int inten) {
  int t = ch * inten + 128;
  return ((t + (t >> 8)) >> 8) & 255;
}
static inline int bilerp8(int c00, int c10, int c01, int c11, int fu, int fv) {
  long long top = (long long)c00 * (256 - fu) + (long long)c10 * fu;
  long long bot = (long long)c01 * (256 - fu) + (long long)c11 * fu;
  long long acc = top * (256 - fv) + bot * fv + 32768;
  return (int)((acc >> 16) & 255);
}
static inline int blend8(int s, int d_, int a) {
  int a5 = (a == 15) ? 16 : a;
  int t = s * a5 + d_ * (16 - a5) + 8;
  return (t >> 4) & 255;
}

struct RefFB {
  std::vector<int> fb;
  std::vector<int> z;
};

struct REdge { long long x1, y1, dx, dy; };

static inline bool edge_hit_int(const REdge& e, int X, int Y, bool flip, long long& raw) {
  long long ppx = 2 * ((long long)X - e.x1) + 1;
  long long ppy = 2 * ((long long)Y - e.y1) + 1;
  long long cr = e.dx * ppy - e.dy * ppx;
  raw = flip ? -cr : cr;
  long long bias = ((e.dy < 0 || (e.dy == 0 && e.dx > 0)) == flip) ? 1 : 0;
  return raw >= bias;
}
// Independent double-precision formulation of the same half-open convention.
static inline bool edge_hit_dbl(const REdge& e, int X, int Y, bool flip) {
  double px = (double)X + 0.5, py = (double)Y + 0.5;
  double side = (double)e.dx * (py - (double)e.y1) - (double)e.dy * (px - (double)e.x1);
  double s = flip ? -side : side;
  double bias = (((e.dy < 0) || (e.dy == 0 && e.dx > 0)) == flip) ? 0.5 : 0.0;
  return s >= bias;
}

static int32_t s24(int64_t v) {
  uint32_t u = (uint32_t)(v & 0xFFFFFFLL);
  if (u & 0x800000u) return (int32_t)(u - 0x1000000u);
  return (int32_t)u;
}
static int32_t mul_q12(int32_t a, int32_t b) {
  int64_t prod = (int64_t)a * (int64_t)b;
  int64_t q;
  if (prod >= 0) q = prod >> 12;
  else q = -(((-prod) + 4095) >> 12); // arithmetic >>>12 (floor)
  return s24(q);
}

struct DrawSpec {
  int ax = 0, ay = 0, bx = 0, by = 0, cx = 0, cy = 0;
  int color = 0;
  int smooth = 0;
  int depth = 0, depth_b = 0, depth_c = 0;
  int light_a = 0, light_b = 0, light_c = 0;
  int tex_en = 0, tex_log2 = 4, tex_wrap = 0, tex_bilinear = 0;
  int blend_en = 0, alpha = 15;
  int uw[3] = {0, 0, 0}, vw[3] = {0, 0, 0}, iw[3] = {0, 0, 0};
  int fsh_en = 0;
};

struct ShaderSpec {
  bool active = false;
  int entry = 0;
  int prog_len = 0;
  uint32_t prog[64] = {0};
  int u[20] = {0};
};

struct CaseCfg {
  int kind = 0; // 0 interior, 1 partial, 2 far, 3 degenerate, 4 shader, 5 adversarial
  int adv_id = -1;
  uint64_t seed = 0;
  int bg = 0;
  int tex_base = 0;
  std::vector<uint16_t> tex; // 1024 texels
  std::vector<DrawSpec> draws;
  ShaderSpec sh;
};

static void shader_exec(const ShaderSpec& sh, int in0, int in1, int in2, int in3,
                        int& o0, int& o1, int& o2) {
  int32_t regs[32] = {0};
  for (int i = 0; i < 20; i++) {
    int idx = (i < 4) ? (4 + i) : (12 + i); // uaddr 0..3 -> R4..R7, 4..19 -> R16..R31
    regs[idx] = s24(sh.u[i]);
  }
  regs[0] = s24(in0); regs[1] = s24(in1); regs[2] = s24(in2); regs[3] = s24(in3);
  int pc = sh.entry;
  for (int step = 0; step < 256; step++) {
    uint32_t ins = sh.prog[pc & 63];
    int op = (ins >> 20) & 15, rd = (ins >> 15) & 31, ra = (ins >> 10) & 31,
        rb = (ins >> 5) & 31, rc = ins & 31;
    if (op == 8) break; // HALT
    int32_t A = regs[ra], B = regs[rb], C = regs[rc];
    int32_t res = 0;
    switch (op) {
      case 1: res = A; break;                               // MOV
      case 2: res = s24((int64_t)A + B); break;             // ADD
      case 3: res = s24((int64_t)A - B); break;             // SUB
      case 4: res = mul_q12(A, B); break;                   // MUL
      case 5: res = s24((int64_t)mul_q12(A, B) + C); break; // MAD
      case 6: res = (A < B) ? A : B; break;                 // MIN
      case 7: res = (A > B) ? A : B; break;                 // MAX
      default: res = 0; break;                              // NOP
    }
    if (op != 0) regs[rd] = res;
    pc = (pc + 1) & 63;
  }
  o0 = (int)(((uint32_t)regs[8] >> 12) & 255);
  o1 = (int)(((uint32_t)regs[9] >> 12) & 255);
  o2 = (int)(((uint32_t)regs[10] >> 12) & 255);
}

static void ref_draw(RefFB& st, const DrawSpec& d, int tex_base,
                     const std::vector<uint16_t>& mem, const ShaderSpec* sh,
                     std::vector<int>* owner = nullptr, int draw_idx = -1) {
  stat_draws++;
  if (d.tex_en) {
    if (d.tex_bilinear) stat_tex_bil++; else stat_tex_near++;
    if (d.tex_wrap) stat_wrap++; else stat_clamp++;
    if (d.tex_log2 == 4) stat_log2_4++; else if (d.tex_log2 == 5) stat_log2_5++;
  } else stat_tex_off++;
  if (d.blend_en) stat_blend_on++; else stat_blend_off++;
  if (d.alpha == 0) stat_alpha0++;
  if (d.alpha == 15) stat_alpha15++;
  if (d.smooth) stat_smooth1++; else stat_smooth0++;
  if (d.fsh_en && sh && sh->active) stat_shader++;

  int z[3] = { d.depth, d.smooth ? d.depth_b : d.depth, d.smooth ? d.depth_c : d.depth };
  int l[3] = { d.smooth ? d.light_a : 255, d.smooth ? d.light_b : 255, d.smooth ? d.light_c : 255 };
  int vx[3] = { d.ax, d.bx, d.cx };
  int vy[3] = { d.ay, d.by, d.cy };
  long long dx = (long long)d.bx - d.ax, dy = (long long)d.by - d.ay;
  long long px2 = 2LL * ((long long)d.cx - d.ax), py2 = 2LL * ((long long)d.cy - d.ay);
  long long cross = dx * py2 - dy * px2;
  if (cross == 0) return;
  bool flip = cross < 0;
  long long area2 = flip ? -cross : cross;

  REdge edges[3];
  for (int i = 0; i < 3; i++) {
    int j = (i + 1) % 3;
    edges[i] = { vx[i], vy[i], (long long)vx[j] - vx[i], (long long)vy[j] - vy[i] };
  }
  int mask = (1 << d.tex_log2) - 1;
  auto texel = [&](int u, int v) -> int {
    int uu = d.tex_wrap ? (u & mask) : (u > mask ? mask : u);
    int vv = d.tex_wrap ? (v & mask) : (v > mask ? mask : v);
    int a = (tex_base + (vv << d.tex_log2) + uu) & ((1 << 18) - 1);
    return mem[a];
  };

  for (int Y = 0; Y < H; Y++) {
    for (int X = 0; X < W; X++) {
      stat_ref_px++;
      long long r0 = 0, r1 = 0, r2 = 0;
      bool i0 = edge_hit_int(edges[0], X, Y, flip, r0);
      bool i1 = edge_hit_int(edges[1], X, Y, flip, r1);
      bool i2 = edge_hit_int(edges[2], X, Y, flip, r2);
      bool hit = i0 && i1 && i2;
      bool f0 = edge_hit_dbl(edges[0], X, Y, flip);
      bool f1 = edge_hit_dbl(edges[1], X, Y, flip);
      bool f2 = edge_hit_dbl(edges[2], X, Y, flip);
      bool fhit = f0 && f1 && f2;
      if (hit != fhit) stat_ref_cov_err++;
      if (!hit) continue;

      long long wa = r1, wb = r2, wc = r0;
      if (wa + wb + wc != area2) stat_ref_wsum_err++;

      long long qz = (wa * z[0] + wb * z[1] + wc * z[2]) / area2;
      long long ql = (wa * ((long long)l[0] << 8) + wb * ((long long)l[1] << 8) +
                      wc * ((long long)l[2] << 8)) / area2;
      int l8 = (int)((ql >> 8) & 255);
      long long qu = (wa * d.uw[0] + wb * d.uw[1] + wc * d.uw[2]) / area2;
      long long qv = (wa * d.vw[0] + wb * d.vw[1] + wc * d.vw[2]) / area2;
      long long qi = (wa * ((long long)d.iw[0] << 8) + wb * ((long long)d.iw[1] << 8) +
                      wc * ((long long)d.iw[2] << 8)) / area2;
      int D = (int)((qi >> 8) & 255);
      long long U = D ? ((qu << 8) / D) : 0;
      long long V = D ? ((qv << 8) / D) : 0;
      if (D && (U > 65535 || V > 65535)) {
        stat_uv_sat_px++;
        if (g_sat_uv) { if (U > 65535) U = 65535; if (V > 65535) V = 65535; }
      }
      int ui = (int)((U >> 8) & 255), vi = (int)((V >> 8) & 255);
      int fu = (int)(U & 255), fv = (int)(V & 255);

      int R, G, B;
      if (d.tex_en) {
        if (d.tex_bilinear) {
          int t00 = texel(ui, vi), t10 = texel(ui + 1, vi);
          int t01 = texel(ui, vi + 1), t11 = texel(ui + 1, vi + 1);
          R = bilerp8(exp5((t00 >> 11) & 31), exp5((t10 >> 11) & 31),
                      exp5((t01 >> 11) & 31), exp5((t11 >> 11) & 31), fu, fv);
          G = bilerp8(exp6((t00 >> 5) & 63), exp6((t10 >> 5) & 63),
                      exp6((t01 >> 5) & 63), exp6((t11 >> 5) & 63), fu, fv);
          B = bilerp8(exp5(t00 & 31), exp5(t10 & 31), exp5(t01 & 31), exp5(t11 & 31), fu, fv);
        } else {
          int t00 = texel(ui, vi);
          R = exp5((t00 >> 11) & 31);
          G = exp6((t00 >> 5) & 63);
          B = exp5(t00 & 31);
        }
      } else {
        R = (d.color >> 16) & 255; G = (d.color >> 8) & 255; B = d.color & 255;
      }

      if (d.fsh_en && sh && sh->active) {
        int o0, o1, o2;
        shader_exec(*sh, l8 << 12, R << 12, G << 12, B << 12, o0, o1, o2);
        R = o0; G = o1; B = o2;
      } else {
        R = shade8(R, l8); G = shade8(G, l8); B = shade8(B, l8);
      }

      int idx = Y * W + X;
      if (d.blend_en) {
        int old = st.fb[idx];
        R = blend8(R, exp5((old >> 11) & 31), d.alpha);
        G = blend8(G, exp6((old >> 5) & 63), d.alpha);
        B = blend8(B, exp5(old & 31), d.alpha);
      }
      if (qz <= st.z[idx]) {
        st.fb[idx] = pack565(R, G, B);
        st.z[idx] = (int)qz;
        if (owner) (*owner)[idx] = draw_idx;
        stat_covered++;
      }
    }
  }
}

// ---------------------------------------------------------------------------
// Random case generation
// ---------------------------------------------------------------------------
static uint64_t mix64(uint64_t z) {
  z += 0x9e3779b97f4a7c15ULL;
  z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
  z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
  return z ^ (z >> 31);
}

struct Rng {
  std::mt19937_64 s;
  explicit Rng(uint64_t seed) : s(seed) {}
  uint32_t u32() { return (uint32_t)s(); }
  int ri(int lo, int hi) { return lo + (int)(s() % (uint64_t)(hi - lo + 1)); }
  int r16() { return (int)(s() & 0xFFFF); }
  bool coin(int num = 1, int den = 2) { return (int)(s() % (uint64_t)den) < num; }
};

static void rand_uv(Rng& r, DrawSpec& d) {
  for (int i = 0; i < 3; i++) {
    if (r.coin(1, 2)) {
      double u = (r.u32() % 10000) / 10000.0 * 40.0 - 4.0;
      double v = (r.u32() % 10000) / 10000.0 * 40.0 - 4.0;
      double w = 0.6 + (r.u32() % 10000) / 10000.0 * 10.0;
      long iw = lround(255.0 / w);
      if (iw < 0) iw = 0;
      if (iw > 255) iw = 255;
      long U = lround(u * 256.0) & 0xFFFF;
      long V = lround(v * 256.0) & 0xFFFF;
      d.uw[i] = (int)(((U * iw + 128) >> 8) & 0xFFFF);
      d.vw[i] = (int)(((V * iw + 128) >> 8) & 0xFFFF);
      d.iw[i] = (int)iw;
    } else {
      d.uw[i] = r.r16();
      d.vw[i] = r.r16();
      d.iw[i] = r.ri(0, 255);
    }
  }
}

static void rand_cfg(Rng& r, DrawSpec& d) {
  d.color = (int)(r.u32() & 0xFFFFFF);
  d.smooth = r.coin(3, 4) ? 1 : 0;
  d.depth = r.r16(); d.depth_b = r.r16(); d.depth_c = r.r16();
  if (r.coin(1, 10)) { int zz = r.coin() ? 0 : 65535; d.depth = d.depth_b = d.depth_c = zz; }
  d.light_a = r.ri(0, 255); d.light_b = r.ri(0, 255); d.light_c = r.ri(0, 255);
  if (r.coin(1, 10)) { int lv = r.coin() ? 255 : 0; d.light_a = d.light_b = d.light_c = lv; }
  d.tex_en = r.coin(3, 5) ? 1 : 0;
  d.tex_log2 = r.coin() ? 5 : 4;
  d.tex_wrap = r.coin() ? 1 : 0;
  d.tex_bilinear = r.coin() ? 1 : 0;
  d.blend_en = r.coin(2, 5) ? 1 : 0;
  d.alpha = r.coin(1, 4) ? 15 : r.ri(0, 14);
  d.fsh_en = 0;
  rand_uv(r, d);
}

static void fix_wrap_zero(DrawSpec& d, Rng& r) {
  // Avoid the raster's hi-1 wrap when all vertices share coordinate 0 (bbox
  // becomes 2047); that probe is kept only in the explicit adversarial case.
  if (d.ax == 0 && d.bx == 0 && d.cx == 0) d.cx = 1 + r.ri(0, 5);
  if (d.ay == 0 && d.by == 0 && d.cy == 0) d.cy = 1 + r.ri(0, 5);
}

static void gen_interior(Rng& r, CaseCfg& c, int nd) {
  for (int k = 0; k < nd; k++) {
    DrawSpec d;
    d.ax = r.ri(0, W - 1); d.ay = r.ri(0, H - 1);
    d.bx = r.ri(0, W - 1); d.by = r.ri(0, H - 1);
    d.cx = r.ri(0, W - 1); d.cy = r.ri(0, H - 1);
    fix_wrap_zero(d, r);
    rand_cfg(r, d);
    c.draws.push_back(d);
  }
  c.kind = 0;
}

static void gen_partial(Rng& r, CaseCfg& c) {
  int nd = 1 + r.ri(0, 1);
  for (int k = 0; k < nd; k++) {
    DrawSpec d;
    for (int tries = 0; tries < 100; tries++) {
      d.ax = r.ri(0, W + 60); d.ay = r.ri(0, H + 60);
      d.bx = r.ri(0, W + 60); d.by = r.ri(0, H + 60);
      d.cx = r.ri(0, W + 60); d.cy = r.ri(0, H + 60);
      bool off = d.ax >= W || d.bx >= W || d.cx >= W || d.ay >= H || d.by >= H || d.cy >= H;
      if (off) break;
    }
    fix_wrap_zero(d, r);
    rand_cfg(r, d);
    c.draws.push_back(d);
  }
  c.kind = 1;
}

static void gen_far(Rng& r, CaseCfg& c) {
  DrawSpec d;
  if (r.coin()) {
    d.ax = r.ri(1900, 2047); d.ay = r.ri(1900, 2047);
    d.bx = r.ri(1900, 2047); d.by = r.ri(1900, 2047);
    d.cx = r.ri(1900, 2047); d.cy = r.ri(1900, 2047);
  } else {
    d.ax = r.ri(W + 80, W + 320); d.ay = r.ri(H + 80, H + 240);
    d.bx = r.ri(W + 80, W + 320); d.by = r.ri(H + 80, H + 240);
    d.cx = r.ri(W + 80, W + 320); d.cy = r.ri(H + 80, H + 240);
  }
  fix_wrap_zero(d, r);
  rand_cfg(r, d);
  c.draws.push_back(d);
  c.kind = 2;
}

static void gen_degenerate(Rng& r, CaseCfg& c) {
  DrawSpec d;
  int mode = r.ri(0, 3);
  if (mode == 0) {
    int x0 = r.ri(1, 200), y0 = r.ri(1, 140);
    int x1 = r.ri(x0, 220), y1 = r.ri(y0, 150);
    d.ax = x0; d.ay = y0; d.bx = x1; d.by = y1;
    d.cx = std::min(2047, std::max(0, 2 * x1 - x0));
    d.cy = std::min(2047, std::max(0, 2 * y1 - y0));
  } else if (mode == 1) {
    d.ax = r.ri(1, W - 1); d.ay = r.ri(1, H - 1);
    d.bx = d.ax; d.by = d.ay;
    d.cx = r.ri(1, W - 1); d.cy = r.ri(1, H - 1);
  } else if (mode == 2) {
    int y = r.ri(1, H - 1);
    d.ax = r.ri(0, W - 1); d.ay = y;
    d.bx = r.ri(0, W - 1); d.by = y;
    d.cx = r.ri(0, W - 1); d.cy = y;
  } else {
    d.ax = r.ri(W + 1, W + 30); d.ay = r.ri(0, H);
    d.bx = std::min(2047, d.ax + r.ri(1, 10)); d.by = std::min(2047, d.ay + r.ri(1, 10));
    d.cx = std::min(2047, d.ax + r.ri(0, 10)); d.cy = std::min(2047, d.ay + r.ri(0, 10));
  }
  fix_wrap_zero(d, r);
  rand_cfg(r, d);
  c.draws.push_back(d);
  c.kind = 3;
}

static void set_verts(DrawSpec& d, int ax, int ay, int bx, int by, int cx, int cy) {
  d.ax = ax; d.ay = ay; d.bx = bx; d.by = by; d.cx = cx; d.cy = cy;
}

static void gen_adversarial(Rng& r, CaseCfg& c, int id) {
  c.kind = 5; c.adv_id = id;
  static const int perm[6][3] = {{0,1,2},{0,2,1},{1,0,2},{1,2,0},{2,0,1},{2,1,0}};
  auto make_perm = [&](DrawSpec& d, const int vx[3], const int vy[3], int p) {
    set_verts(d, vx[perm[p][0]], vy[perm[p][0]], vx[perm[p][1]], vy[perm[p][1]],
              vx[perm[p][2]], vy[perm[p][2]]);
  };
  if (id >= 0 && id <= 5) {
    DrawSpec d;
    int vx[3] = {10, 14, 11}, vy[3] = {10, 11, 15};
    make_perm(d, vx, vy, id);
    d.color = 0xABCDEF; d.smooth = 1;
    d.depth = 0xC000; d.depth_b = 0x4000; d.depth_c = 0x9000;
    d.light_a = 255; d.light_b = 200; d.light_c = 120;
    d.tex_en = 1; d.tex_log2 = 4; d.tex_wrap = 1; d.tex_bilinear = id & 1;
    d.blend_en = (id >= 3);
    d.alpha = (id * 5) % 16;
    d.uw[0] = 1000; d.uw[1] = 8000; d.uw[2] = 200;
    d.vw[0] = 500; d.vw[1] = 3000; d.vw[2] = 9000;
    d.iw[0] = 255; d.iw[1] = 200; d.iw[2] = 120;
    c.draws.push_back(d);
    c.bg = 0x102030;
  } else if (id >= 6 && id <= 11) {
    DrawSpec d;
    int vx[3] = {20, 220, 25}, vy[3] = {20, 25, 150};
    make_perm(d, vx, vy, id - 6);
    d.color = 0x112233; d.smooth = 1;
    d.depth = 65535; d.depth_b = 65535; d.depth_c = 65535;
    d.light_a = 255; d.light_b = 255; d.light_c = 255;
    d.tex_en = 1; d.tex_log2 = 5; d.tex_wrap = 0; d.tex_bilinear = 1;
    d.blend_en = 0; d.alpha = 15;
    d.uw[0] = 0; d.uw[1] = 0xFFFF; d.uw[2] = 0x8000;
    d.vw[0] = 0; d.vw[1] = 0x8000; d.vw[2] = 0xFFFF;
    d.iw[0] = 255; d.iw[1] = 255; d.iw[2] = 255;
    c.draws.push_back(d);
    c.bg = 0;
  } else if (id >= 12 && id <= 17) {
    DrawSpec d;
    int vx[3] = {0, W - 1, 0}, vy[3] = {0, 0, H - 1};
    make_perm(d, vx, vy, id - 12);
    d.smooth = 1; d.depth = 0x5000 + id * 0x100; d.depth_b = 0x5100; d.depth_c = 0x5200;
    d.light_a = 255; d.light_b = 180; d.light_c = 60;
    d.alpha = 6; d.color = 0xFF8800;
    if ((id - 12) & 1) {
      d.tex_en = 1; d.tex_log2 = 4; d.tex_wrap = ((id - 12) % 3 == 0); d.tex_bilinear = 0;
      d.blend_en = 1;
      d.uw[0] = 500; d.uw[1] = 9000; d.uw[2] = 300;
      d.vw[0] = 400; d.vw[1] = 7000; d.vw[2] = 2000;
      d.iw[0] = 255; d.iw[1] = 128; d.iw[2] = 64;
    } else {
      d.tex_en = 0; d.blend_en = ((id - 12) % 4 == 0);
    }
    c.draws.push_back(d);
    c.bg = 0x0A0B0C;
  } else if (id == 18) {
    DrawSpec d; set_verts(d, 200, 140, 239, 140, 239, 159);
    d.color = 0xFF8800; d.smooth = 0; d.depth = 0x4000; d.tex_en = 0; d.blend_en = 0;
    c.draws.push_back(d); c.bg = 0x001020;
  } else if (id == 19) {
    DrawSpec d; set_verts(d, 200, 140, 250, 140, 250, 180);
    d.color = 0x3366FF; d.smooth = 1; d.depth = 0x3000; d.depth_b = 0x3500; d.depth_c = 0x4000;
    d.light_a = 255; d.light_b = 100; d.light_c = 50; d.tex_en = 0; d.blend_en = 0;
    c.draws.push_back(d); c.bg = 0x001020;
  } else if (id == 20) {
    DrawSpec d; set_verts(d, 239, 159, 240, 159, 240, 160);
    d.color = 0xFFFFFF; d.smooth = 0; d.depth = 0; d.tex_en = 0; d.blend_en = 0;
    c.draws.push_back(d); c.bg = 0;
  } else if (id == 21) {
    DrawSpec d; set_verts(d, 230, 150, 240, 150, 240, 160);
    d.color = 0x00FF00; d.smooth = 1; d.depth = 0x2000; d.depth_b = 0x2100; d.depth_c = 0x2200;
    d.light_a = 255; d.light_b = 220; d.light_c = 180;
    d.tex_en = 1; d.tex_log2 = 4; d.tex_wrap = 0; d.tex_bilinear = 0;
    d.uw[0] = 100; d.uw[1] = 4000; d.uw[2] = 8000;
    d.vw[0] = 200; d.vw[1] = 1000; d.vw[2] = 5000;
    d.iw[0] = 255; d.iw[1] = 255; d.iw[2] = 255;
    d.blend_en = 0;
    c.draws.push_back(d); c.bg = 0x010203;
  } else if (id == 22) {
    DrawSpec d; set_verts(d, 30, 20, 210, 30, 50, 140);
    d.color = 0x223344; d.smooth = 1; d.depth = 0x6000; d.depth_b = 0x6100; d.depth_c = 0x6200;
    d.light_a = 255; d.light_b = 200; d.light_c = 100;
    d.tex_en = 1; d.tex_log2 = 5; d.tex_wrap = 1; d.tex_bilinear = 1;
    d.uw[0] = 3000; d.uw[1] = 12000; d.uw[2] = 500;
    d.vw[0] = 800; d.vw[1] = 9000; d.vw[2] = 4000;
    d.iw[0] = 0; d.iw[1] = 0; d.iw[2] = 0;
    d.blend_en = 0;
    c.draws.push_back(d); c.bg = 0x050505;
  } else if (id == 23) {
    DrawSpec d; set_verts(d, 20, 20, 220, 140, 30, 120);
    d.color = 0x556677; d.smooth = 1; d.depth = 0x1000; d.depth_b = 0x1100; d.depth_c = 0x1200;
    d.light_a = 255; d.light_b = 128; d.light_c = 64;
    d.tex_en = 1; d.tex_log2 = 5; d.tex_wrap = 0; d.tex_bilinear = 0;
    d.uw[0] = 200; d.uw[1] = 3000; d.uw[2] = 15000;
    d.vw[0] = 100; d.vw[1] = 6000; d.vw[2] = 900;
    d.iw[0] = 0; d.iw[1] = 1; d.iw[2] = 255;
    d.blend_en = 0;
    c.draws.push_back(d); c.bg = 0x050505;
  } else if (id == 24) {
    DrawSpec a; set_verts(a, 20, 20, 220, 20, 220, 140);
    a.color = 0xFF0000; a.smooth = 0; a.depth = 0x8000; a.tex_en = 0; a.blend_en = 0;
    DrawSpec b; set_verts(b, 20, 20, 120, 140, 220, 140);
    b.color = 0x00FF00; b.smooth = 0; b.depth = 0x8000; b.tex_en = 0;
    b.blend_en = 1; b.alpha = 0;
    c.draws.push_back(a); c.draws.push_back(b); c.bg = 0x000080;
  } else if (id == 25) {
    DrawSpec a; set_verts(a, 10, 10, 230, 20, 230, 150);
    a.color = 0x112233; a.smooth = 1; a.depth = 0x7000; a.depth_b = 0x7000; a.depth_c = 0x7000;
    a.light_a = 255; a.light_b = 200; a.light_c = 150;
    a.tex_en = 0; a.blend_en = 1; a.alpha = 15;
    DrawSpec b; set_verts(b, 20, 30, 220, 40, 100, 140);
    b.color = 0xAABBCC; b.smooth = 1; b.depth = 0x6FFF; b.depth_b = 0x6FFF; b.depth_c = 0x6FFF;
    b.light_a = 255; b.light_b = 180; b.light_c = 100;
    b.tex_en = 0; b.blend_en = 1; b.alpha = 5;
    c.draws.push_back(a); c.draws.push_back(b); c.bg = 0x4080C0;
  } else if (id == 26) {
    DrawSpec d; set_verts(d, 0, 0, 0, 0, 0, 0);
    d.color = 0x123456; d.smooth = 0; d.depth = 0; d.tex_en = 0; d.blend_en = 0;
    c.draws.push_back(d); c.bg = 0xFFFFFF;
  } else if (id == 27) {
    DrawSpec d; set_verts(d, 0, 0, 60, 40, 120, 80);
    d.color = 0xFFFFFF; d.smooth = 1; d.depth = 0; d.tex_en = 0; d.blend_en = 0;
    c.draws.push_back(d); c.bg = 0x000000;
  } else if (id == 28) {
    DrawSpec d; set_verts(d, 2040, 2040, 2047, 2040, 2040, 2047);
    d.color = 0xFFFFFF; d.smooth = 0; d.depth = 0;
    d.tex_en = 1; d.tex_log2 = 4; d.tex_wrap = 1; d.tex_bilinear = 0;
    d.uw[0] = 0; d.uw[1] = 500; d.uw[2] = 100; d.vw[0] = 0; d.vw[1] = 100; d.vw[2] = 500;
    d.iw[0] = 255; d.iw[1] = 255; d.iw[2] = 255; d.blend_en = 0;
    c.draws.push_back(d); c.bg = 0x222222;
  } else { // id == 29
    DrawSpec d; set_verts(d, 0, 0, 2047, 100, 100, 2047);
    d.color = 0xCCDDEE; d.smooth = 1;
    d.depth = 0x4000; d.depth_b = 0x5000; d.depth_c = 0x6000;
    d.light_a = 255; d.light_b = 170; d.light_c = 90;
    d.tex_en = 0; d.blend_en = 0;
    c.draws.push_back(d); c.bg = 0x101010;
  }
}

static void gen_shader_program(Rng& r, CaseCfg& c) {
  c.sh.active = true;
  c.sh.entry = r.coin(1, 3) ? (r.coin() ? 16 : 32) : 0;
  if (c.sh.entry > 32) c.sh.entry = 32;
  for (int i = 0; i < 20; i++) {
    if (r.coin(1, 2)) c.sh.u[i] = s24((int64_t)r.ri(-4096, 4096));
    else c.sh.u[i] = s24((int64_t)(int32_t)r.u32());
  }
  std::vector<int> def = {0,1,2,3,4,5,6,7,16,17,18,19,20,21,22,23};
  auto emit = [&](int op, int rd, int ra, int rb, int rc) {
    if (c.sh.prog_len >= 26) return;
    c.sh.prog[c.sh.entry + c.sh.prog_len++] =
        ((uint32_t)op << 20) | ((uint32_t)rd << 15) | ((uint32_t)ra << 10) |
        ((uint32_t)rb << 5) | (uint32_t)rc;
  };
  emit(1, 8, 1, 0, 0);
  emit(1, 9, 2, 0, 0);
  emit(1, 10, 3, 0, 0);
  def.push_back(8); def.push_back(9); def.push_back(10);
  int K = 5 + (int)(r.u32() % 8); // 5..12
  const int ops[7] = {1, 2, 3, 4, 5, 6, 7};
  for (int i = 0; i < K; i++) {
    int op = r.coin(1, 12) ? 0 : ops[r.u32() % 7];
    int rd = 8 + (int)(r.u32() % 8);
    int ra = def[r.u32() % def.size()];
    int rb = def[r.u32() % def.size()];
    int rc = def[r.u32() % def.size()];
    emit(op, rd, ra, rb, rc);
    if (op != 0) {
      bool seen = false;
      for (int v : def) if (v == rd) seen = true;
      if (!seen) def.push_back(rd);
    }
  }
  emit(8, 0, 0, 0, 0); // HALT
}

// Shader case with per-pixel-constant shader inputs (smooth=0, untextured
// flat colour or identical texture attributes at all vertices). A one-pixel
// output delay is invisible here, so this isolates shader ISA/arithmetic.
static void gen_shader_arith(Rng& r, CaseCfg& c) {
  c.kind = 4;
  gen_shader_program(r, c);
  DrawSpec d;
  bool corner = r.coin();
  if (corner) {
    set_verts(d, r.coin() ? 0 : 4, r.coin() ? 0 : 4,
              W - 1 - r.ri(0, 4), r.ri(0, 4),
              r.ri(0, 4), H - 1 - r.ri(0, 4));
  } else {
    set_verts(d, r.ri(0, W - 1), r.ri(0, H - 1), r.ri(0, W - 1), r.ri(0, H - 1),
              r.ri(0, W - 1), r.ri(0, H - 1));
  }
  fix_wrap_zero(d, r);
  d.color = (int)(r.u32() & 0xFFFFFF);
  d.smooth = 0;
  d.depth = r.r16(); d.depth_b = r.r16(); d.depth_c = r.r16();
  d.light_a = r.ri(0, 255); d.light_b = r.ri(0, 255); d.light_c = r.ri(0, 255);
  d.tex_en = r.coin() ? 1 : 0;
  d.tex_log2 = r.coin() ? 5 : 4;
  d.tex_wrap = r.coin() ? 1 : 0;
  d.tex_bilinear = r.coin() ? 1 : 0;
  d.blend_en = r.coin(1, 3) ? 1 : 0;
  d.alpha = r.coin(1, 3) ? 15 : r.ri(0, 14);
  // Identical attributes at all three vertices -> constant interpolated UV.
  int uw = r.r16(), vw = r.r16(), iw = r.ri(0, 255);
  if (r.coin(1, 2)) { uw = 256; vw = 0; iw = 1; } // divider boundary variant
  for (int i = 0; i < 3; i++) { d.uw[i] = uw; d.vw[i] = vw; d.iw[i] = iw; }
  d.fsh_en = 1;
  if (r.coin(1, 2)) {
    // Two draws: a plain fixed-function triangle underneath, then an
    // overlapping shader triangle (exercises blend destination with shader).
    DrawSpec u;
    set_verts(u, r.ri(0, 30), r.ri(0, 30), r.ri(W - 60, W - 1), r.ri(0, 40),
              r.ri(0, 40), r.ri(H - 60, H - 1));
    u.color = (int)(r.u32() & 0xFFFFFF);
    u.smooth = 0; u.depth = r.r16(); u.tex_en = 0; u.blend_en = 0; u.fsh_en = 0;
    c.draws.push_back(u);
  }
  c.draws.push_back(d);
}

// Shader case with dynamically varying inputs (smooth light and/or texture):
// exposes fragment-shader pipeline alignment issues such as the one-pixel
// stale-result lag found in v0.8.
static void gen_shader_dynamic(Rng& r, CaseCfg& c) {
  c.kind = 4;
  gen_shader_program(r, c);
  int nd = r.coin(1, 2) ? 1 : 2;
  for (int k = 0; k < nd; k++) {
    DrawSpec d;
    if (r.coin(1, 2)) {
      int p[4][2] = {{0, 0}, {W - 1, 0}, {W - 1, H - 1}, {0, H - 1}};
      int sel[4] = {0, 1, 2, 3};
      for (int i = 3; i > 0; i--) std::swap(sel[i], sel[r.ri(0, i)]);
      set_verts(d, p[sel[0]][0], p[sel[0]][1], p[sel[1]][0], p[sel[1]][1],
                p[sel[2]][0], p[sel[2]][1]);
    } else {
      set_verts(d, r.ri(0, W - 1), r.ri(0, H - 1), r.ri(0, W - 1), r.ri(0, H - 1),
                r.ri(0, W - 1), r.ri(0, H - 1));
    }
    fix_wrap_zero(d, r);
    rand_cfg(r, d);
    d.fsh_en = 1;
    c.draws.push_back(d);
  }
}

static CaseCfg make_case(int idx, uint64_t master, int kind, int adv_id, bool shader_arith) {
  CaseCfg c;
  c.seed = mix64(master * 0x100000001b3ULL + (uint64_t)idx);
  Rng r(c.seed);
  c.bg = (int)(r.u32() & 0xFFFFFF);
  c.tex_base = r.ri(0, 254) * 1024;
  c.tex.assign(1024, 0);
  for (int i = 0; i < 1024; i++) c.tex[i] = (uint16_t)r.u32();
  switch (kind) {
    case 0: gen_interior(r, c, 1 + r.ri(0, 2)); break;
    case 1: gen_partial(r, c); break;
    case 2: gen_far(r, c); break;
    case 3: gen_degenerate(r, c); break;
    case 4:
      if (shader_arith) gen_shader_arith(r, c);
      else gen_shader_dynamic(r, c);
      break;
    case 5: gen_adversarial(r, c, adv_id); break;
    default: gen_interior(r, c, 1); break;
  }
  return c;
}

// ---------------------------------------------------------------------------
// RTL command execution
// ---------------------------------------------------------------------------
static void clear_inputs() {
  g.start = 0; g.clear = 0; g.color = 0;
  g.ax = g.ay = g.bx = g.by = g.cx = g.cy = 0;
  g.depth = 0; g.depth_b = 0; g.depth_c = 0;
  g.smooth_en = 0; g.light_a = g.light_b = g.light_c = 0;
  g.tex_en = 0; g.tex_base = 0; g.tex_log2 = 0; g.tex_wrap = 0; g.tex_bilinear = 0;
  g.blend_en = 0; g.alpha = 0;
  g.uw_a = g.uw_b = g.uw_c = 0; g.vw_a = g.vw_b = g.vw_c = 0;
  g.iw_a = g.iw_b = g.iw_c = 0;
  g.xform_en = 0; g.clip_en = 0; g.vsh_en = 0; g.fsh_en = 0;
  g.vsh_entry = 0; g.fsh_entry = 0;
  g.sh_pwe = 0; g.sh_paddr = 0; g.sh_pdata = 0;
  g.sh_uwe = 0; g.sh_uaddr = 0; g.sh_udata = 0;
  g.read_x = 0; g.read_y = 0;
}

static void pwrite(int addr, uint32_t w) {
  g.sh_uwe = 0; g.sh_pwe = 1; g.sh_paddr = (uint16_t)(addr & 63); g.sh_pdata = w & 0xFFFFFF;
  tick();
  g.sh_pwe = 0; g.sh_paddr = 0; g.sh_pdata = 0;
}
static void uwrite(int idx, int val) {
  g.sh_pwe = 0; g.sh_uwe = 1; g.sh_uaddr = (uint16_t)(idx & 31); g.sh_udata = (uint32_t)val & 0xFFFFFF;
  tick();
  g.sh_uwe = 0; g.sh_uaddr = 0; g.sh_udata = 0;
}

// Returns cycles, or -1 on timeout, -2 if unexpectedly busy, -3 if not idle after done.
static long long issue_clear(int color, long long limit) {
  if (g.busy) return -2;
  g.clear = 1; g.color = (uint32_t)color & 0xFFFFFF;
  g.start = 1;
  tick();
  g.start = 0; g.clear = 0; g.color = 0;
  long long cyc = 0;
  while (!g.done) {
    if (!g.busy || ++cyc > limit) return -1;
    tick();
  }
  if (g.busy) return -3;
  return cyc;
}

static long long issue_draw(const DrawSpec& d, const ShaderSpec& sh, int tex_base, long long limit) {
  if (g.busy) return -2;
  g.clear = 0;
  g.color = (uint32_t)d.color & 0xFFFFFF;
  g.ax = d.ax; g.ay = d.ay; g.bx = d.bx; g.by = d.by; g.cx = d.cx; g.cy = d.cy;
  g.smooth_en = d.smooth ? 1 : 0;
  g.depth = d.depth; g.depth_b = d.depth_b; g.depth_c = d.depth_c;
  g.light_a = d.light_a; g.light_b = d.light_b; g.light_c = d.light_c;
  g.tex_en = d.tex_en ? 1 : 0;
  g.tex_base = (uint32_t)tex_base & 0x3FFFF;
  g.tex_log2 = d.tex_log2; g.tex_wrap = d.tex_wrap ? 1 : 0; g.tex_bilinear = d.tex_bilinear ? 1 : 0;
  g.blend_en = d.blend_en ? 1 : 0; g.alpha = d.alpha;
  g.uw_a = d.uw[0]; g.uw_b = d.uw[1]; g.uw_c = d.uw[2];
  g.vw_a = d.vw[0]; g.vw_b = d.vw[1]; g.vw_c = d.vw[2];
  g.iw_a = d.iw[0]; g.iw_b = d.iw[1]; g.iw_c = d.iw[2];
  g.xform_en = 0; g.clip_en = 0; g.vsh_en = 0;
  g.fsh_en = d.fsh_en ? 1 : 0;
  g.fsh_entry = d.fsh_en ? (uint16_t)sh.entry : 0;
  g.vsh_entry = 0;
  g.start = 1;
  tick();
  g.start = 0; g.color = 0; g.fsh_en = 0; g.fsh_entry = 0;
  long long cyc = 0;
  while (!g.done) {
    if (!g.busy || ++cyc > limit) return -1;
    tick();
  }
  if (g.busy) return -3;
  return cyc;
}

static void dump_draw(FILE* f, int i, const DrawSpec& d, int tex_base) {
  fprintf(f, "    draw %d: A=(%d,%d) B=(%d,%d) C=(%d,%d) color=%06X smooth=%d\n",
          i, d.ax, d.ay, d.bx, d.by, d.cx, d.cy, d.color, d.smooth);
  fprintf(f, "      depth=%d/%d/%d light=%d/%d/%d\n",
          d.depth, d.depth_b, d.depth_c, d.light_a, d.light_b, d.light_c);
  fprintf(f, "      tex_en=%d base=%d log2=%d wrap=%d bil=%d blend=%d alpha=%d fsh=%d\n",
          d.tex_en, tex_base, d.tex_log2, d.tex_wrap, d.tex_bilinear, d.blend_en, d.alpha, d.fsh_en);
  fprintf(f, "      uw=[%u,%u,%u] vw=[%u,%u,%u] iw=[%u,%u,%u]\n",
          d.uw[0] & 0xFFFF, d.uw[1] & 0xFFFF, d.uw[2] & 0xFFFF,
          d.vw[0] & 0xFFFF, d.vw[1] & 0xFFFF, d.vw[2] & 0xFFFF,
          d.iw[0] & 0xFF, d.iw[1] & 0xFF, d.iw[2] & 0xFF);
}

struct MisRec { int x, y, got, want, owner; };
struct CaseResult {
  bool pass = true;
  long long mismatches = 0;
  int first_x = -1, first_y = -1, first_got = 0, first_want = 0;
  int fail_draw = -1;
  std::string err;
  long long cycles = 0;
  std::vector<MisRec> mis;
  std::vector<int> ref_fb_snapshot;
  long long uv_sat_before = 0;
};

static CaseResult run_case(const CaseCfg& c) {
  CaseResult res;
  clear_inputs();
  g.reset = 1; tick(); g.reset = 0;
  res.uv_sat_before = stat_uv_sat_px;

  if (c.sh.active) {
    for (int i = 0; i < c.sh.prog_len; i++) pwrite(c.sh.entry + i, c.sh.prog[c.sh.entry + i]);
    for (int i = 0; i < 20; i++) uwrite(i, c.sh.u[i]);
  }
  tm.load(c.tex_base, c.tex);

  const long long LIMIT = 30000000;
  long long cyc = issue_clear(c.bg, LIMIT);
  res.cycles += cyc;
  if (cyc < 0) { res.pass = false; res.err = "clear failed/timeout"; return res; }

  RefFB ref;
  ref.fb.assign(NPIX, pack565((c.bg >> 16) & 255, (c.bg >> 8) & 255, c.bg & 255));
  ref.z.assign(NPIX, 65535);
  std::vector<int> owner(NPIX, -1);

  for (size_t i = 0; i < c.draws.size(); i++) {
    const DrawSpec& d = c.draws[i];
    cyc = issue_draw(d, c.sh, c.tex_base, LIMIT);
    res.cycles += cyc;
    if (cyc < 0) {
      res.pass = false; res.err = "draw failed/timeout";
      res.fail_draw = (int)i;
      return res;
    }
    ref_draw(ref, d, c.tex_base, tm.mem, d.fsh_en ? &c.sh : nullptr, &owner, (int)i);
  }

  for (int y = 0; y < H; y++) {
    for (int x = 0; x < W; x++) {
      int got = readpx(x, y);
      int want = ref.fb[y * W + x];
      if (got != want) {
        res.mismatches++;
        if (res.first_x < 0) {
          res.first_x = x; res.first_y = y; res.first_got = got; res.first_want = want;
        }
        if (res.mis.size() < 8) res.mis.push_back({x, y, got, want, owner[y * W + x]});
      }
    }
  }
  if (res.mismatches) { res.pass = false; res.ref_fb_snapshot = ref.fb; }
  return res;
}

// ---------------------------------------------------------------------------
// Minimal directed reproducers ("Vgpu repro")
// ---------------------------------------------------------------------------
static void fill_gradient_texture(std::vector<uint16_t>& tex) {
  tex.assign(1024, 0);
  for (int v = 0; v < 16; v++)
    for (int u = 0; u < 16; u++)
      tex[v * 32 + u] = (uint16_t)pack565((u * 16) & 255, (v * 16) & 255, ((u + v) * 8) & 255);
}

static void run_repro() {
  printf("# Minimal reproducers for findings\n");

  // ---- Repro 1: fragment shader one-pixel stale-result lag ---------------
  {
    clear_inputs();
    g.reset = 1; tick(); g.reset = 0;
    // MOV R8,R0 ; MOV R9,R0 ; MOV R10,R0 ; HALT  (output = light)
    pwrite(0, 0x140000); pwrite(1, 0x148000); pwrite(2, 0x150000); pwrite(3, 0x800000);
    for (int i = 0; i < 20; i++) uwrite(i, 0);
    CaseCfg c; c.bg = 0x000000; c.tex.assign(1024, 0);
    DrawSpec d;
    set_verts(d, 0, 0, 16, 0, 0, 16);
    d.color = 0x000000; d.smooth = 1;
    d.depth = 1000; d.depth_b = 1000; d.depth_c = 1000;
    d.light_a = 0; d.light_b = 255; d.light_c = 0;
    d.tex_en = 0; d.blend_en = 0; d.fsh_en = 1;
    c.draws.push_back(d);
    c.sh.active = true; c.sh.entry = 0; c.sh.prog_len = 4;
    c.sh.prog[0] = 0x140000; c.sh.prog[1] = 0x148000;
    c.sh.prog[2] = 0x150000; c.sh.prog[3] = 0x800000;
    long long cyc = issue_clear(c.bg, 30000000);
    issue_draw(d, c.sh, 0, 30000000);
    RefFB ref; ref.fb.assign(NPIX, 0); ref.z.assign(NPIX, 65535);
    std::vector<int> owner(NPIX, -1);
    ref_draw(ref, d, 0, tm.mem, &c.sh, &owner, 0);
    // Collect covered pixels in raster scan order (row-major).
    std::vector<std::tuple<int,int,int,int>> cov; // x,y,got,want
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
      if (owner[y * W + x] == 0) cov.emplace_back(x, y, readpx(x, y), ref.fb[y * W + x]);
    }
    int mis = 0, lag = 0;
    for (size_t i = 0; i < cov.size(); i++) {
      auto [x, y, got, want] = cov[i];
      if (got != want) {
        mis++;
        if (i > 0 && got == std::get<3>(cov[i - 1])) lag++;
      }
    }
    printf("REPRO1 fragment_shader_pixel_lag: tri=(0,0),(16,0),(0,16) smooth=1 light=0/255/0 depth=1000 "
           "tex=0 blend=0 fsh=1 prog=[MOV R8,R0; MOV R9,R0; MOV R10,R0; HALT] (output=light)\n");
    printf("REPRO1 covered=%zu mismatches=%d got_equals_previous_pixel_want=%d\n",
           cov.size(), mis, lag);
    for (size_t i = 0; i < cov.size() && i < 8; i++) {
      auto [x, y, got, want] = cov[i];
      printf("REPRO1   pixel(%d,%d) got=%04X want=%04X%s\n", x, y, got, want,
             (got == want) ? "" : "  <-- MISMATCH");
    }
    // Also report raw light values for the first two pixels to make the
    // one-pixel displacement obvious (output channels are the interpolated
    // light byte repeated in R,G,B).
    printf("REPRO1 note: expected colour = pack565(light,light,light); hardware shows the previous covered pixel's light\n");
  }

  // ---- Repro 2: uvdiv overflow vs texture.inc exact division ------------
  {
    clear_inputs();
    g.reset = 1; tick(); g.reset = 0;
    std::vector<uint16_t> tex; fill_gradient_texture(tex);
    int base = 0; tm.load(base, tex);
    CaseCfg c; c.bg = 0x000000; c.tex = tex; c.tex_base = base;
    DrawSpec d;
    set_verts(d, 0, 0, 16, 0, 0, 16);
    d.color = 0; d.smooth = 0; d.depth = 1000;
    d.tex_en = 1; d.tex_log2 = 4; d.tex_wrap = 1; d.tex_bilinear = 0;
    d.blend_en = 0;
    d.uw[0] = 256; d.uw[1] = 256; d.uw[2] = 256;
    d.vw[0] = 0; d.vw[1] = 0; d.vw[2] = 0;
    d.iw[0] = 1; d.iw[1] = 1; d.iw[2] = 1;
    c.draws.push_back(d);
    long long cyc = issue_clear(c.bg, 30000000);
    issue_draw(d, c.sh, base, 30000000);
    // exact texture.inc reference (no 16-bit saturation)
    g_sat_uv = false;
    RefFB rex; rex.fb.assign(NPIX, 0); rex.z.assign(NPIX, 65535);
    std::vector<int> ownx(NPIX, -1);
    ref_draw(rex, d, base, tm.mem, nullptr, &ownx, 0);
    // hardware-divider reference (saturating 16-bit quotient)
    g_sat_uv = true;
    RefFB rsat; rsat.fb.assign(NPIX, 0); rsat.z.assign(NPIX, 65535);
    std::vector<int> owns(NPIX, -1);
    ref_draw(rsat, d, base, tm.mem, nullptr, &owns, 0);
    int cov = 0, diff_rtl_exact = 0, diff_rtl_sat = 0;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
      if (ownx[y * W + x] == 0 || owns[y * W + x] == 0) {
        cov++;
        int got = readpx(x, y);
        if (got != rex.fb[y * W + x]) diff_rtl_exact++;
        if (got != rsat.fb[y * W + x]) diff_rtl_sat++;
      }
    }
    int got0 = readpx(1, 1);
    printf("REPRO2 uvdiv_overflow_vs_texture_inc: tri=(0,0),(16,0),(0,16) smooth=0 depth=1000 "
           "tex=1 log2=4 wrap=1 nearest uw=256 vw=0 iw=1 at all vertices (valid encoding: u=255.996, w=255)\n");
    printf("REPRO2 interpolated U=(256<<8)/1=65536 -> uvdiv 16-bit quotient saturates to 0xFFFF; "
           "texture.inc exact division gives U=65536 (ui=0,fu=0)\n");
    printf("REPRO2 pixel(1,1): RTL got=%04X  texture.inc_exact_want=%04X  saturating_16bit_want=%04X\n",
           got0, rex.fb[1 * W + 1], rsat.fb[1 * W + 1]);
    printf("REPRO2 covered=%d pixels: RTL differs from texture.inc exact reference at %d pixels; "
           "RTL differs from saturating 16-bit divider model at %d pixels\n",
           cov, diff_rtl_exact, diff_rtl_sat);
  }
  fflush(stdout);
}

int main(int argc, char** argv) {
  if (argc > 1 && std::strcmp(argv[1], "repro") == 0) {
    run_repro();
    return 0;
  }
  int cases = 200;
  uint64_t seed = 20261218ULL;
  int only = -1;
  if (argc > 1) cases = std::atoi(argv[1]);
  if (argc > 2) seed = std::strtoull(argv[2], nullptr, 0);
  if (argc > 3) only = std::atoi(argv[3]);
  if (cases < 1) { fprintf(stderr, "usage: %s [cases] [seed] [only_case]\n", argv[0]); return 2; }
  if (only >= cases) only = -1;

  std::vector<int> kinds;
  int n_shader = std::min(20, std::max(12, cases / 10));
  int n_adv = 30;
  int n_partial = cases / 5;
  int n_far = 6;
  int n_degen = 10;
  if (n_shader + n_adv + n_partial + n_far + n_degen > cases) {
    n_adv = std::min(n_adv, cases);
    n_partial = cases / 6;
    n_far = 3; n_degen = 5;
    n_shader = std::max(6, n_shader / 2);
  }
  int n_interior = cases - (n_shader + n_adv + n_partial + n_far + n_degen);
  if (n_interior < 0) n_interior = 0;
  for (int i = 0; i < n_interior; i++) kinds.push_back(0);
  for (int i = 0; i < n_partial; i++) kinds.push_back(1);
  for (int i = 0; i < n_far; i++) kinds.push_back(2);
  for (int i = 0; i < n_degen; i++) kinds.push_back(3);
  for (int i = 0; i < n_shader; i++) kinds.push_back(4);
  for (int i = 0; i < n_adv; i++) kinds.push_back(5);
  while ((int)kinds.size() < cases) kinds.push_back(0);
  {
    std::mt19937_64 sh(mix64(seed ^ 0x5A5A5A5A12345678ULL));
    for (int i = (int)kinds.size() - 1; i > 0; i--) {
      int j = (int)(sh() % (uint64_t)(i + 1));
      std::swap(kinds[i], kinds[j]);
    }
  }

  std::vector<CaseCfg> cfgs;
  cfgs.reserve(cases);
  int adv_count = 0, shader_count = 0;
  for (int i = 0; i < cases; i++) {
    int kind = kinds[i];
    bool arith = false;
    int adv = -1;
    if (kind == 5) adv = adv_count++ % 30;
    if (kind == 4) { arith = ((shader_count++) % 2 == 0); }
    cfgs.push_back(make_case(i, seed, kind, adv, arith));
  }

  printf("# Dash-GPU v0.8 differential fuzz: cases=%d seed=%llu only=%d\n",
         cases, (unsigned long long)seed, only);
  printf("# RTL build: gpu top W=%d H=%d; TexMem latency=%d ticks; ref uvdiv: 16-bit saturating\n",
         W, H, tm.latency);

  int pass = 0, fail = 0, ran = 0;
  std::vector<int> failed_ids;
  for (int i = 0; i < cases; i++) {
    if (only >= 0 && i != only) continue;
    ran++;
    const CaseCfg& c = cfgs[i];
    CaseResult r = run_case(c);
    stat_kind[c.kind]++;
    if (stat_uv_sat_px > r.uv_sat_before) stat_cases_uv_sat++;
    if (r.pass) {
      pass++;
      if (only >= 0 || cases <= 40) {
        printf("case %03d PASS kind=%d adv=%d draws=%zu\n", i, c.kind, c.adv_id, c.draws.size());
      }
    } else {
      fail++;
      failed_ids.push_back(i);
      printf("case %03d FAIL kind=%d adv=%d draws=%zu seed=0x%016llX mismatches=%lld",
             i, c.kind, c.adv_id, c.draws.size(), (unsigned long long)c.seed, r.mismatches);
      if (r.first_x >= 0)
        printf(" first=(%d,%d) got=%04X want=%04X", r.first_x, r.first_y, r.first_got, r.first_want);
      if (!r.err.empty()) printf(" err=\"%s\"", r.err.c_str());
      printf("\n");
      if (r.fail_draw >= 0) printf("  failed draw index %d\n", r.fail_draw);
      for (const auto& m : r.mis) {
        printf("    mismatch (%d,%d) got=%04X want=%04X owner_draw=%d\n", m.x, m.y, m.got, m.want, m.owner);
      }
      if (r.first_x >= 0 && !r.ref_fb_snapshot.empty()) {
        auto at = [&](int x, int y) { return (x >= 0 && y >= 0 && x < W && y < H) ? r.ref_fb_snapshot[y * W + x] : -1; };
        int fx = r.first_x, fy = r.first_y;
        printf("    neighbor refs around (%d,%d): left=%04X right=%04X up=%04X down=%04X\n",
               fx, fy, at(fx-1,fy), at(fx+1,fy), at(fx,fy-1), at(fx,fy+1));
      }
      for (size_t k = 0; k < c.draws.size(); k++) dump_draw(stdout, (int)k, c.draws[k], c.tex_base);
      if (c.sh.active) {
        printf("    shader: entry=%d len=%d uniforms=[", c.sh.entry, c.sh.prog_len);
        for (int k = 0; k < 20; k++) printf("%s%06X", k ? "," : "", c.sh.u[k] & 0xFFFFFF);
        printf("]\n    prog=[");
        for (int k = 0; k < c.sh.prog_len; k++) printf("%s%06X", k ? "," : "", c.sh.prog[c.sh.entry + k] & 0xFFFFFF);
        printf("]\n");
      }
    }
  }

  if (cases > 40 && only < 0) {
    printf("# outcomes: ");
    for (int i = 0; i < cases; i++) {
      bool isfail = std::find(failed_ids.begin(), failed_ids.end(), i) != failed_ids.end();
      putchar(isfail ? 'F' : '.');
      if ((i + 1) % 64 == 0) printf("\n#           ");
    }
    printf("\n");
  }

  printf("STATS ran=%d pass=%d fail=%d\n", ran, pass, fail);
  printf("STATS draws=%lld covered_px=%lld ref_px=%lld\n", stat_draws, stat_covered, stat_ref_px);
  printf("STATS kinds interior=%lld partial=%lld far=%lld degen=%lld shader=%lld adv=%lld\n",
         stat_kind[0], stat_kind[1], stat_kind[2], stat_kind[3], stat_kind[4], stat_kind[5]);
  printf("STATS tex off=%lld nearest=%lld bilinear=%lld wrap=%lld clamp=%lld log2_4=%lld log2_5=%lld\n",
         stat_tex_off, stat_tex_near, stat_tex_bil, stat_wrap, stat_clamp, stat_log2_4, stat_log2_5);
  printf("STATS blend off=%lld on=%lld alpha0=%lld alpha15=%lld smooth0=%lld smooth1=%lld shader_draws=%lld\n",
         stat_blend_off, stat_blend_on, stat_alpha0, stat_alpha15, stat_smooth0, stat_smooth1, stat_shader);
  printf("STATS uvdiv_overflow covered_px=%lld cases=%lld (modeled as 16-bit saturation; exact texture.inc would wrap)\n",
         stat_uv_sat_px, stat_cases_uv_sat);
  printf("STATS ref_internal cov_err=%lld wsum_err=%lld\n", stat_ref_cov_err, stat_ref_wsum_err);
  if (fail) {
    printf("FAILED_CASES:");
    for (int id : failed_ids) printf(" %d", id);
    printf("\n");
  }
  printf("%s\n", fail == 0 ? "FUZZ PASS" : "FUZZ FAIL");
  return fail == 0 ? 0 : 1;
}
