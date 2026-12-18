# Dash-GPU v1.x performance plan — from 2.93 Mpx/s to Pinedra-beating fill rate

Status: plan for the v1.0 performance milestone. Reads-only source: `/workspace/Dash-GPU` (v0.8).
Every number in this document is either **measured** (v0.7 evidence, or the v0.8 bench re-run in
`v08_bench_rerun.txt`) or **an estimate** produced by `perf_model.py` / `cache_model.py` in this
directory. Estimates are marked "(est.)" and are only as good as the assumptions in §10.

Companion files: `v1_targets_vs_pinedra.md` (scorecard), `perf_model.py` + `perf_model.out`,
`cache_model.py` + `cache_model.out`, `v08_bench_rerun.txt`.

---

## 1. Goal and metric definitions

Beat Pinedra GPU (pinedra.ai, core 1.6.2, Cyclone V SE 5CSEBA6, 100–125 MHz): **2 pixels/clk**
bilinear → 200 Mpx/s at 100 MHz, 250 Mpx/s at 125 MHz; **~0.8 M tris/s** hardware triangle setup;
texture cache delivering **800 M texel reads/s**; tile-based deferred renderer with 32 × 32 tiles.

Dash-GPU v1.0 targets, on the same class of metric:

| Metric | Definition used here | v1.0 target |
| --- | --- | --- |
| Fill rate, peak | covered px/s, bilinear 1 texture, quad fully covered | **400 Mpx/s** (4 px/clk @ 100 MHz) |
| Fill rate, sustained | v0.7 bench rect: 200×120 px as two right triangles, rho = covered/candidate = 0.5, bilinear | **370 Mpx/s** (est.) with span skipping; 197 Mpx/s at the v1.0-rc milestone (no span) |
| Fill rate, full-screen 240×160 | 2 triangles, 1:1 texture, bilinear | **~10,000 fps** (est.) at 100 MHz |
| Texel read rate | 4 texels/px from the on-chip cache | **1.6 G/s** peak |
| Triangles/s, screen-space | 4×4 right triangles, host-transformed | **7.7–9 M/s** (est.) |
| Triangles/s with HW vertex shader | 44-word demo program | **1.4 M/s** (est.) |
| Clock | LFE5U-85F-6 post-route | **100 MHz** (85 MHz floor, 125 MHz stretch) |
| Shader throughput | fragment program, 4 lanes | same px/clk as fixed-function (est.) |

"rho" is the fraction of raster candidates that are covered pixels. The v0.7 bench rectangle has
rho = 0.5 because each right triangle covers half of its bounding box; all the repo's demo geometry
(split quads, small triangles) is rho ≈ 0.5–0.6, so this is the number that matters.

---

## 2. Where we are today (measured)

v0.7 ECP5 fit (`evidence/v0.7/route.txt`, after the SHADE split, before shader/clip cores):
6,474 FF, 10,135 comb, **76 DP16KD**, **71 MULT18X18D**, 114 I/O, **35.65 MHz** post-route
(critical path = fast-path combine: colour → shade → blend → write register, ~28 ns).

v0.8 re-run of `bench.cpp` in a private copy of the v0.8 RTL (`v08_bench_rerun.txt`) reproduces
the v0.7 numbers **exactly** (48,087 / 291,726 / 60.0 / 77.3 cycles): the new shader and clip cores
cost nothing when disabled, and v0.8 still has no map/route (essential P0 item).

Measured v0.7 @ 35.65 MHz, 240×160:

| Workload | Cycles | Cycles/px | Rate |
| --- | ---: | ---: | ---: |
| clear | 38,401 | 1.000 | 35.65 Mpx/s |
| untextured 200×120 (2 tris) | 48,087 | 2.004 | 17.79 M covered px/s |
| nearest textured | 48,087 | 2.004 | 17.79 Mpx/s |
| **bilinear textured** | 291,726 | **12.155** | **2.93 Mpx/s** (11.7 M texel reads/s) |
| bilinear, depth-failed | 65,831 | 2.743 | 13.00 Mpx/s |
| 1,000 × 4×4 right tris, untextured | 60,000 | 60.0 cyc/tri | 0.594 Mtris/s |
| 1,000 × 4×4 right tris, bilinear | 77,340 | 77.3 cyc/tri | 0.461 Mtris/s |

### 2.1 Where the cycles go (bilinear 12.155 cyc/px, measured decomposition)

1. **Raster candidate scan — 2.00 cyc/px.** The raster visits the bounding box of each right
   triangle at one candidate/clk, and half of the box is empty. This is a *floor of 0.5 px/clk* on
   everything the current raster (or any scalar raster) does.
2. **Per-pixel stall — 10.155 cyc/px.** In slow (bilinear) mode `advance = (state == IDLE)`, so the
   raster stops dead for every covered pixel while the back end runs
   IDLE→CHECK→TEX(4 requests + 4 responses, serialised)→SHADE→SHADE2→WRITE. This is the single
   largest term: **84 % of bilinear cycles**.
3. **Per-command drain — ~39–44 cycles/tri.** `busy`/drain logic forbids back-to-back commands;
   for a 4×4 triangle that is 2/3 of the cost (60 cyc/tri = 4 setup + 16 scan + 40 drain).
4. **Clock — 35.65 MHz** limited by one combinational colour path in the fast path.
5. **Triangle-rate cliff in v0.8 (est., not yet measured):** the vertex path is serial per command:
   `xform` fixed path = 12 MAC + 3×26-cycle divide = **90 cyc/tri**; with the vertex shader
   = 3×(44-word program) + 78 = **~216 cyc/tri** → 1.1 M/s and 0.46 M/s at 100 MHz, i.e. the
   *shader* path is already below Pinedra's 0.8 M tris/s before any raster work.

### 2.2 Where the resources go (v0.7 map = 71 DSP, 76 DP16KD)

DSP 71 (est. attribution from the RTL): 5 × `interp16` = 15 mults of 24×16 → **30 DSP**;
3 × `bilerp` (called on cr/cg/cb) = 18 mults (17×17 and 26×26) → **18 DSP**;
`shade` ×6 instances → **6 DSP**; `blend8` ×6 → 12 small mults; `xform` 4×18×18 → **4 DSP**.
The multipliers are almost entirely in the **per-pixel** datapath, which is why naive lane
replication (4 × 66 = 264 > 156) does not fit and §4.4/§4.5 replace them.

BRAM 76 = 38,400 px × 32 bit (RGB565 + 16-bit depth) = 67 DP16KD + 9 for the rest. **A 4-banked
full-screen frame buffer would be 4 × 34 = 134 DP16KD colour only (268 with depth) — it does not
fit.** This is the decisive argument for a tile buffer (§4.6).

---

## 3. The v1.0 architecture in one picture

```
 host reg bus ──► dash_host ──► cmd_fifo (16 x 384b) ──► front end (xform / clip, 2-context)
                                                              │ triangle descriptor → ext. ring
                                                              ▼
                                                     binner ──► per-tile linked lists (BRAM pool)
                                                              │
                tile scheduler ──► tilebuf (4 banks 32x32x32, ping-pong, valid bitmap)
                      │                    ▲ write                 │
                      ▼                    │                       ▼
               raster_quad (Q quads/clk) ──┴──► fg_pipe (N=4 lanes)   tile_wb ──► mem_if (128b burst)
                      │                            │  dda16 x5/lane        ▲
                      │                            │  uvdiv x2/lane        │
                      └─ coverage mask ───────────►│  tex_fetch/tex_cache ─┘ (8-texel line, 2 ports)
                                                   │  bilerp3 → shade3 → blend3 → pack565
                                                   ▼
                                          shader_simd (4-wide fragment, 3-wide vertex)
```

New sources live in `v1/` and export **`module gpu` with the same port list** so every existing
test bench (`Vgpu`) compiles unchanged; the top-level v0.8 `gpu.sv` stays byte-identical as the
reference. Makefile: `make test-v1`, `make diff-v1`, `make bench2`, `make v1-route`.

### 3.1 Module list

| Module (file) | Status | Role | Key parameters |
| --- | --- | --- | --- |
| `gpu` (`gpu.sv`) | keep untouched | v0.8 reference, all recorded hashes | W, H |
| `gpu` (`v1/gpu.sv`) | new | tile loop + immediate-mode fallback + top wiring | W, H, LANES=4, Q=1, TW=32, TH=32 |
| `cmd_fifo` (`v1/cmd_fifo.sv`) | new | 16 × 384-bit command queue, `full/empty/count` | DEPTH=16, W=384 |
| `binner` (`v1/binner.sv`) | new | bbox→tile list append, linked list, shared pool, overflow | TW, TH, POOL=8192 |
| `raster_quad` (`v1/raster_quad.sv`) | new (from `raster.sv`) | 2×2 quad edge raster, Q quads/clk, coverage mask, tile-clipped bbox | Q=1 |
| `fg_pipe` (`v1/fg_pipe.sv`) | new | N-lane fragment pipeline, fully pipelined, single `adv` enable | LANES=4 |
| `dda16` (in `v1/fg_pipe.sv`) | new | incremental bit-exact attribute stepper (replaces `interp16`) | — |
| `bilerp3`, `shade3`, `blend3` (in `v1/fg_pipe.sv`) | new | algebraically identical, 3 mult/channel | — |
| `tex_fetch` (`v1/tex_cache.sv`) | new | per-quad 4 × 128-bit line registers, tag compare, texel select | LINE=8 |
| `tex_cache` (`v1/tex_cache.sv`) | new | 64-entry direct-mapped 8-texel line cache, 2 fill ports | ENTRIES=64 |
| `tilebuf` (`v1/tilebuf.sv`) | new | 4 banks × 256 × 32-bit (rgb565 + z16), valid bitmap, ping-pong | TW=32, TH=32 |
| `tile_wb` (`v1/tilebuf.sv`) | new | 128-bit burst readback, 8 px/beat | — |
| `mem_if` (`v1/mem_if.sv`) | new | 128-bit burst arbiter + tagged response FIFO (variable latency) | DEPTH=8 |
| `shader_simd` (`v1/shader_simd.sv`) | new | N-wide SIMD, shared fetch/decode, per-lane regfile + 24×24 mult | LANES=4 |
| `xform` (`xform.sv` → `v1/xform.sv`) | modify | 3-lane SIMD vsh, 3 divides in parallel, 2-context hand-off | — |
| `clip` (`clip.sv` → `v1/clip.sv`) | modify | register the combinational `*`/`/` (function unchanged) | — |
| `dash_host` (`host.sv` → `v1/host.sv`) | modify | FIFO push, status/count bit, legacy register map kept | — |

---

## 4. Design notes (concrete RTL)

### 4.1 Command FIFO and drain removal (P1)

`dash_host` keeps its register map. The existing command latches (colour, depth/light, uv/iw,
texture state, transform enables, shader entries) form a ~384-bit word that is pushed into
`cmd_fifo` on the `start` bit when `!full`; `busy` = (`!empty`) | work outstanding, `done` pulses
when the queue is empty and the pipe is idle (host_test and the demo loops keep working). New
status bit 0x48 bit 2 = `full`, and 0x4C = pending-command count.

The reference core drains ~39 cycles after `finished` because the next command must not read depth
that is still in flight. v1 replaces the drain with **write forwarding**: the fast/slow write
registers (address + colour + depth, ≤ 4 entries) are compared against the read address at the
`rpix/rz` stage; on a match the write data is forwarded. With forwarding, the next command's
setup (4 cycles) and first pixels start while the previous triangle's last pixels drain.

Expected: 60 → ~22 cyc/tri (est.) → 0.59 → 1.6 Mtris/s at 35.65 MHz, 4.5 Mtris/s at 100 MHz.
Verification: `bench` unchanged; new randomised back-to-back stress (100k triangles, random
command spacing 0..3 cycles) diffed against the legacy core.

### 4.2 Quad raster `raster_quad` (P6, + span P8)

- 2 × 2 quads, stepped 2 px in x / 2 px in y; **one quad (4 candidate px) per clock, Q = 1,
  four lanes**. Q is a parameter: Q = 2 with LANES = 8 is the fallback alternative of §4.3.
- Edge evaluators: the existing 3 × 26-bit signed `e[i]`, `row[i]`, `sx[i]`, `sy[i]` are kept
  exactly (same bias, same `flip`, same top-left rule) and extended to the 4 quad positions:
  each edge adds `sx`, `sy`, `sx+sy` (constant offsets) → 3 edges × 3 extra adders of 26 bit
  (≈ 150 LUT; ×Q if Q > 1). The **coverage mask is the same predicate** `e[0]>=0 && e[1]>=0 && e[2]>=0`
  evaluated at the same pixel centres, so fill rules and boundary pixels are bit-identical by
  construction.
- Outputs per accepted quad-pair: `cov[7:0]`, quad origin `qx,qy` (tile-local, 5 bits each).
  Edge weights `wa,wb,wc` no longer leave the raster (the fragment lanes use the DDA, §4.4).
- Empty quads produce no lanes; the raster's own advance is 1 quad-pair/clk.
- **Tile-clipped bbox:** `tx,ty` (tile origin) and `tw,th` clip the scan to the tile. Edge values at
  the tile origin are computed by `e_tile = e_bbox + sx*dx + sy*dy` (two 13×11 mults per edge per
  tile, or shifted adds since dx,dy are multiples of 32).
- **Conservative span skipping (P8, part of v1.0):** per quad-row the triangle's x span is
  `[xL, xR]` from the two active edges (edge walkers with fractional slopes); quads outside are
  skipped. The masks remain the only authority on coverage, so this is pure culling, no fill-rule
  risk. Gains ~1.3–2× on rho < 0.5 triangles (thin slivers) and is what lets N = 8 / 125 MHz go
  past 4 px/clk.

### 4.3 Fragment lanes and the lane ↔ quad-position mapping (P6, P8)

**Lanes are indexed by quad position** (lane 0..3 = (0,0),(1,0),(0,1),(1,1) of the 2×2 quad).
This keeps the texel fetch quad-coherent (the four lanes share 3–4 texture lines, §4.5) and makes
the DDA a single stepping engine per attribute. The cost is utilisation at rho < 1: an uncovered
lane is masked off, so a quad with 2 covered pixels still costs one slot.

> **Consequence (this drives the rest of the plan).** With quad-positional lanes the fill rate is
> **4·rho px/clk**, independent of how fast the raster scans. At rho = 0.5 (the v0.7 bench rect and
> most of the demo geometry) that is 2 px/clk = **197 Mpx/s @ 100 MHz** — parity with Pinedra's
> 200 Mpx/s @ 100 MHz and below its 250 Mpx/s @ 125 MHz. Two ways to beat it; v1.0 needs one:
>
> 1. **Conservative span skipping (P8, primary).** The raster visits only the row span
>    `[xL(y), xR(y)]` of the triangle instead of its bounding box, so rho → ≈ 0.95 → **~3.7 px/clk
>    ≈ 370 Mpx/s @ 100 MHz** with the same 4 lanes and the same clock. Per quad-row the DDA state
>    at the span start is re-seeded by a small `attr_seed` block (5 × 24×16 mults + one pipelined
>    divide, ~10 DSP, ~1.2k FF, run once per row, overlapped with the previous row).
> 2. **LANES = 8, Q = 2 (alternative).** Two quads/clk into two lane groups: 4 px/clk at rho 0.5,
>    8 px/clk dense — but ~38k FF, ~124 DSP (79 %) and a lower clock (~80 MHz → 311 Mpx/s at
>    rho 0.5). Kept as the fallback if span skipping under-delivers.
>
> Rejected: an 8→4 coverage compactor (packing covered pixels from two quads into four arbitrary
> lanes). Lane pixels would then advance by variable strides, which the exact DDA cannot step
> cheaply, and the texel fetch would lose quad coherence.

Pipeline (`fg_pipe`, single global enable `adv`, one cycle per stage):

| Stage | Content | Registers per lane |
| --- | --- | --- |
| S0 | accept quad token: tile-local x,y, mask; issue tilebuf read | 10 + 1 |
| S1 | old z arrives; depth test `pz <= old_z` (early reject mask) | 16 + 16 |
| S2 | DDA attribute values: z, light, u, v, i (16-bit each) | 80 |
| S3 | uvdiv start (`num = {N,8'b0}`, `den = i[15:8]`), 17 stages, unchanged module | 24+8 |
| S4–S19 | uvdiv pipeline; sideband delay (x,y,z,light,mask) | ~41 |
| S20 | texel address for 4 texels, line tag compare, fill request | 4 × 12 |
| S21 | texel select from line registers (4 × 16 bit) | 64 |
| S22 | bilerp stage 1: top, bot per channel (3 × 2 × 17 bit) | 102 |
| S23 | bilerp stage 2 + round → rgb 24 bit | 24 |
| S24 | shade (light × channel) → 24 bit | 24 |
| S25 | blend with old colour (delayed 7 stages from S1) → 24 bit | 24 |
| S26 | pack565, depth, write tilebuf (bank = {y[0],x[0]}) | 32 |

Latency ≈ 27 cycles, throughput 4 px/clk. The sideband delay is the main FF cost of the 17-stage
divider (~40 bit × 17 × 4 lanes ≈ 2,700 FF); if FF pressure appears, swap `uvdiv` for the exact
reciprocal-fixup version (table 256×16, 1 mult + 1 fixup, 3-cycle latency, saves ≈ 6.5k FF — and is
bit-exact, see §4.4).

Tile-buffer read-after-write hazard: the tilebuf read is issued ~7 stages before the write
(S1 vs S26 is 25, but the read can be scheduled late using the delayed x,y, so the in-flight
window is the write stage count, ~7). Forward the newest matching in-flight write per bank:
7 entries × (8-bit addr + 32-bit data) × 4 banks ≈ 1,120 FF. Fallback for bring-up: drain the
pipe between triangles within a tile (costs ~27 cyc/tri/tile → unacceptable at 4,608 tris; only
use it in the very first simulation model).

### 4.4 Bit-exact attribute interpolation: `dda16` (P5) — the key enabler for 4 lanes

Replicating the existing `interp16` ×5 per lane costs 20 pipelines ≈ 19k FF, 20k LUT and
**120 DSP** (24×16 mults) — the DSPs alone exceed the 85F budget (156 total). `dda16` replaces the
per-pixel weighted-sum-plus-divide with an **exact incremental floor division**:

For one attribute with vertex values `a,b,c` and edge weights `wa,wb,wc` (already biased the same
way as today) the numerator is `N(x,y) = wa(x,y)·a + wb(x,y)·b + wc(x,y)·c`, an affine integer
function of x,y with per-step increments `dx_num = sx[1]·a + sx[2]·b + sx[0]·c` (and `dy_num`).
With `A = area2` precompute once per triangle `(kx, dx) = divmod(dx_num, A)`,
`(ky, dy) = divmod(dy_num, A)` and the DDA state `(q, r)` meaning `floor(N/A) = q`, `N mod A = r`:

```
step x:  r' = r + dx;  if (r' >= A) begin r' -= A; q' = q + kx + 1; end else q' = q + kx;
```

This is exact for every pixel of the bbox (verified for 200,000 random cases in `cache_model.py`:
q,r equal `divmod(N0 + dx, A)`), because the invariant `N = q·A + r` is preserved by the update.
The first state is `divmod(N0, A)` computed at the DDA origin (the tile-grid-aligned bbox corner);
rows start from the row-start state, which is itself advanced by the y-step only (all rows start
at the same x0).  Widths: `q` signed 32-bit (extrapolated values outside the triangle can be
large; covered pixels are always in 0..65535), `r` unsigned 24-bit (`r < area2 < 2^24`),
step constants `k` 20-bit signed, `d` 24-bit.

Per lane: 5 attrs × (32 + 24) = 280 FF and 5 × (56-bit add + 24-bit compare-sub) ≈ 400 LUT.
Per triangle (shared): 15 divmods (`N0, dx, dy` × 5 attrs) via the area2 reciprocal and a shared
40×24 multiplier: ≈ 15–25 cycles/tri (est.), hidden behind the previous triangle by the command
FIFO. Per tile-touch: `q_tile = q_bbox + cols·kx32 + rows·ky32` (small mults, 2 cycles).
Bring-up path: the DDA is swapped in at LANES = 1 (P5) and validated against `interp16` before
the lane count rises to 4 (P6). Replicating `interp16` at LANES = 4 would cost ~120 DSP and is not
used; at LANES = 2 it would fit (60 DSP) but is not needed. The DDA cannot jump by arbitrary x, which
is why span skipping re-seeds per row (P8) instead of jumping; for the bbox walk of P1–P7 it simply
steps through uncovered candidates.

Other datapath exactness rewrites (all algebraically identical integers):
- `bilerp3`: `top = (c00<<8) + (c10-c00)*fu`, `bot` likewise, `acc = (top<<8) + (bot-top)*fv + 32768`
  → 3 signed 9×8 mults per channel instead of 6 (17×17 + 26×26): 18 → **9 DSP per lane**.
- `blend8`: `t = (d<<4) + (s-d)*a5 + 8` → 1 signed 9×5 mult per channel (LUT mult).
- `shade` unchanged (6 → 3 DSP/lane, or LUT mult).
- `uvdiv` reused unchanged (bit-exact, LUT-only, 816 FF per divider).
- Optional exact reciprocal `uvdiv2`: `R = floor(2^24/D)`, `q0 = (num·R)>>24`,
  `q = q0 + ((q0+1)·D <= num)`; since `num/D − num·R/2^24 < num/2^24 < 1`, `q0` is within 1 of the
  true quotient → bit-exact for all 24-bit / 8-bit cases. 3-cycle latency, ~4 DSP or LUT mults.

### 4.5 Texture fetch and cache (P2)

Strategy: **line registers in front, a small direct-mapped line cache behind, burst memory last**.
Texel garble is removed by the per-quad line set; the cache absorbs vertical reuse; memory sees a
negligible rate.

- **Line = 8 texels (128 bit), aligned on u[2:0]**, address `line = (v << (log2-3)) + (u >> 3)`.
- `tex_fetch`: **4 line registers** of 128 bit + 16-bit tags (512 FF + 64), shared by the quad.
  For the 4 pixels × 2 rows the distinct line addresses are ≤ 4 at 1:1 (typically 3); tag compare
  is 8 × 16-bit comparators; a miss allocates a register and issues a fill to `tex_cache`.
  Texel select: per lane 2 taps per row from an 8-texel 16-bit word (8:1 mux ≈ 48 LUT/tap) plus the
  line-crossing case → est. 1,500–2,000 LUT for all 4 lanes.
- `tex_cache`: 64 entries direct-mapped (index = line[5:0]), 128-bit words, **2 fill read ports**;
  a fill miss emits one 128-bit burst beat (8 texels) on `mem_if` and fills on the tagged response.
  Quad replay (`cache_model.out` §2): 2.53 line lookups per quad and only **0.25 fills/quad** at
  1:1 (0.58 at 2× minification, 1.17 at 4×) → one fill port is enough at 1:1 and two ports cover
  4×+ minified quads; a quad can touch up to 8 distinct lines so the fetcher stalls on its own
  input rather than on the main pixel pipeline.
- **Hit-rate math (replay, `cache_model.py`)** for the bench stream (32×32 repeat texture,
  u = 0..32 texels over 200 px, v = 0..32 over 120 rows, quad order):

  | Organisation | line lookups/px | register hit | memory lines/px |
  | --- | ---: | ---: | ---: |
  | 8-texel line, 4 line regs, 32-entry DM (per-pixel) | 2.24 | 97.9 % | **0.007** (176 lines / 24,040 px) |
  | **per-quad, 4 shared line regs, 64-entry DM** | 2.53/quad | 89.9 % | **0.007** (164 lines) |
  | 4-texel line, 4 line regs, 32-entry DM | 2.48 | 96.2 % | 0.013 |
  | 8-texel line, 2 regs, 32-entry DM | 2.24 | 78.1 % | 0.007 |
  | 8-texel, 4 regs, 16-entry DM | 2.24 | 97.9 % | 0.008 |
  | 16×16 px → 32 texels (2 texel/px) | 2.25 | 99.9 % | 0.001 |
  | minified 0.5 texel/px | 2.24 | 96.0 % | 0.018 |
  | minified 0.25 texel/px | 2.24 | 92.3 % | 0.039 |

  So the **4 line registers do the work** and the 32–64 entry cache is only needed for inter-row
  reuse: external memory sees **0.007 lines/px ≈ 0.9 bit/px** (vs 64 bit/px without a cache).
  98.6 % of bilinear texel reads are served on chip (0.007 lines/px × 8 texels = 0.056 texels/px
  from memory); 4.0 texels/px × 400 Mpx/s = **1.6 G texel reads/s** (Pinedra: 0.8 G/s) with
  essentially no memory traffic. Minification does not hurt
  bandwidth; it only aliases (mipmaps remain out of scope).
- The `tex_fetch` output goes through a small in-order FIFO (8 × 256-bit, or BRAM) so that fills
  burst without stalling the main pixel pipeline; only a full FIFO stalls `adv`.
- Variable latency: `mem_if` returns tagged responses; a response FIFO decouples the 4-tick
  fixed-latency assumption of the v0.6 model (a random-latency bench test 2..12 ticks proves it).

### 4.6 Tile-based rendering: `binner`, `tilebuf`, `tile_wb` (P4)

Tile 32 × 32, screen 240×160 = 8 × 5 = **40 tiles**; 640×480 = 20 × 15 = 300; 1280×720 = 40 × 23 = 920.

- **`tilebuf`**: word = {z[15:0], rgb565[15:0]}; **4 banks by {y[0], x[0]}**, each 256 × 32 bit =
  8,192 bits = 1 DP16KD → **4 DP16KD**, 1R1W per bank, one bank per lane. Ping-pong (2 buffers)
  = 8 DP16KD. Depth now lives *only* here: the 16-bit full-screen depth buffer (34 DP16KD) and
  its external traffic disappear.
- **Per-tile valid bitmap** (1,024 bits): first write to a pixel treats old z as 0xFFFF and old
  colour as the background → **no tile clear at all** (a 256-cycle clear per tile would have cost
  10k cycles per 240×160 frame, more than the render itself). At writeback, invalid pixels emit
  the background. The `clear` command becomes "set bg colour, clear the 40-bit tile-valid mask"
  → ~0 cycles instead of 38,401.
- **`binner`**: triangle bbox → tile range; append the triangle's 16-bit descriptor index to each
  tile's **linked list** in a shared entry pool (entry = {tri_idx[15:0], next[15:0]} = 32 bit).
  Pool 8,192 entries = 8,192 × 32 bit = 262,144 bits = 16 DP16KD (18,432 bit each);
  per-tile head/tail 40 × 32 bit = 160 FF. Linked lists rather than fixed per-tile bins avoid
  per-tile overflow for clustered geometry; the demos need ≈ 6k entries (4,608-tri torus at ~1.3
  tiles/tri), the 20-layer overdraw ≈ 40×2×28 = 2,240. Overflow policy: when the pool is full the
  binner stops accepting and the frame falls back to a **direct (immediate) tile-less pass** for the
  remaining triangles — documented and tested, but expected never to fire at 240×160/640×480.
  **Descriptor source:** the triangle descriptor (≈ 352 bit: vertices, attributes, texture state,
  colour, shader selects) is **not stored on chip** — the bin list holds an index into a command
  ring in external memory that `mem_if` fetches per tile-touch (Pinedra does the same). Traffic:
  ~6k touches × 48 B = 290 KB/frame ≈ 17 MB/s at 60 fps.
- **Tile scheduler**: for each tile, walk its list, load the descriptor, clip the triangle's bbox
  to the tile, run `raster_quad` + `fg_pipe` for that triangle, then next. Submission order
  within a tile is preserved by list append order → alpha blending is identical to immediate mode.
- **`tile_wb`**: 32 rows × 4 beats = 128 beats of 128 bit (8 px/beat) per tile; with ping-pong
  the writeback of tile k overlaps the render of tile k+1 (render of a full tile at 4 px/clk = 256
  cycles > 128 writeback cycles). This is also why 4 px/clk needs either this burst path or a
  4-banked frame buffer — a single 1-px/clk BRAM writeback would cap the design at 1 px/clk
  (1024 writeback cycles per 256 render cycles).
- **On-chip 240×160 alternative**: ping-pong tile buffers + a 4-banked on-chip colour FB is
  134 DP16KD; total BRAM 176/208 (85 %) — fits but is tight, so the headline configuration uses an
  external 128-bit burst FB, and the 240×160 sim target can use either.
- **Ordering/limits**: tiles are drained in tile order, so mid-frame `read_x/read_y` is only valid
  after `done` (all existing tests already read after done). A partial-scene draw over a
  *previous* frame needs the tile loaded from the FB first (tile load path, 128 beats) — not needed
  by any current demo; listed as an open item.

### 4.7 Memory interface `mem_if` (P2/P4)

128-bit requests, 8-beat bursts, request kinds: texture line fill (1 beat), descriptor fetch
(3 beats), tile writeback (128 beats per tile as 32 row bursts of 4 beats), optional tile load.
Arbitration: writeback > descriptor > texture fill (texture misses are 0.007 lines/px so this
costs nothing). A tagged response FIFO (8 entries) removes the fixed-latency assumption.

**Bandwidth budget at the target**: 400 Mpx/s × 16 bit = **800 MB/s of frame-buffer writes**
(128-bit beats every 2 clocks at 100 MHz). That requires a real SDRAM burst port (32-bit DDR at
100 MHz, or 16-bit DDR at 200 MHz). Texture reads add ~1 MB/s (cache). Triangle descriptors
~17 MB/s. For reference, DE10-Nano DDR3 is >1 GB/s. If a board has only a 16-bit single-data-rate
SDRAM, the fill rate is capped by the FB port; the 240×160 on-chip configuration is the
no-external-bandwidth demonstration.

### 4.8 Clock and pipelining to 100 MHz (P3)

- The 35.65 MHz critical path is `color_r → shade → blend → w_color` (~28 ns, one register at each
  end). Split it: register `shade` outputs, then `blend` outputs (the v0.7 SHADE split already
  did this for the slow path only). Target: every stage is one multiplier or one adder/compare
  between registers (18×18 in a MULT18X18D + registered pipeline is ~5 ns on -6; a 40-bit
  carry chain is ~4 ns on ECP5).
- Other known long paths: the fast-path combine (fixed above); the **raster's 26-bit edge chain**
  (`e[i] <= e[i] + sx`, `row + sy`) — fine; the **clip** combinational 64-bit `*` and `/` in
  `clip.sv` functions — must be registered (a 64-bit divider in combinational logic is both the
  area and timing disaster the README already flags); `xform`'s 50-bit shift-subtract divider is
  a clean 1-bit-per-stage chain (keep, 24 stages).
- High-fanout `adv`/`en` (currently drives ~1,000 FF in `interp16` chains): replicate per-stage
  enables (Yosys will buffer the net, a replicated enable avoids a single 28 ns-class route).
  Also prefer per-stage `valid` over a global `adv` where stages can be mask-stalled individually.
- Targets: 85 MHz floor (achievable without a floorplan fight), 100 MHz stretch, 125 MHz only with
  a faster part (speed grade 8 or a larger device) — 8 ns per stage on 85F-6 is very tight.
- Verification: `make v1-route SEED=n` (n = 1..3) at `--freq 100`; record the worst path; the
  cycle counts in simulation must not change (the pipeline splits are counted as extra stages).
- Device note: LFE5U-85F is the largest ECP5. Faster/larger options if 100 MHz fails: same part in
  speed grade 8 (-8F: same package, ~+25–30 % Fmax), or a larger device (Gowin GW5A-138,
  Artix-7 XC7A100T/200T) where 8 lanes at 125 MHz also become comfortable.

### 4.9 SIMD shaders and the v0.8 front-end cliff (P7)

- **Fragment:** `shader_simd #(.LANES(4))` — one fetch/decode, per-lane 32×24 register file
  (768 FF/lane) and 24×24 → 2–3 MULT18X18D per lane; same 24-bit ISA, same 64-word program memory
  (shared). A program of L instructions has L cycles *latency*, throughput 1 quad/clk. The variable
  L is absorbed by the sideband FIFO already present at the texel fetch (pixel metadata waits for
  its shader result); pipeline a 4-deep `fsh` valid shift register so masked lanes keep working.
  The v0.8 scalar fragment path costs ~44+ cycles per pixel with the demo program — this must be
  fixed or the shader demos (scene 10) drop to 0.02 px/clk.
- **Vertex:** 3-lane SIMD (one lane per vertex) runs the 44-word demo program in 44 cycles + 1,
  and the three 24-bit divides run **in parallel** (3 shift-subtract dividers, or one radix-4
  divider at 13 cycles) → 44 + 14 ≈ 58 cycles/tri instead of 216. The fixed matrix path becomes
  12 + 14 ≈ 26 cycles/tri instead of 90. With the FIFO's 2-context front end the transform of
  triangle N+1 overlaps rasterisation of N, so throughput = max(transform, raster) → 1.4–2.5 M
  tris/s (est.) with the shader on.
- The 24×24 multiply: both cores currently infer a full `A*B`; decompose into 18×18 partial
  products explicitly (2 DSP + shift-add) so Yosys does not over-allocate.

---

## 5. Numbers (all estimates from `perf_model.py`)

Model: for a workload with bbox candidates K, covered px P, N lanes, Q quads/clk:
`cycles = max(quads/Q, P/N) + ntri·(setup 4 + bin 2 + 3·(tiles−1) + xform)`, where
`quads = K/4` for the bbox walk and `quads = min(K/4, P/4/0.95)` with span skipping. Calibrated to
the v0.7 measurements to within 0.05 cyc/px (§10).

### 5.1 Fill rate

| Workload | v0.7 (measured) | v1.0-rc: N=4 Q=1 @100 | **v1.0: N=4 Q=1 + span @100** | v1.0 @85 (floor) | alt: N=8 Q=2 @80 |
| --- | ---: | ---: | ---: | ---: | ---: |
| W1 bench rect 200×120 bilinear (rho .5) | 12.155 cyc/px → 2.93 Mpx/s | 0.507 → 197 Mpx/s | **0.270 → 370 Mpx/s** | 0.270 → 315 | 0.257 → 311 |
| W2 240×160 frame bilinear | 12.155 → 2.93 | 0.506 → 198 | **0.270 → 371** | 0.270 → 315 | 0.256 → 312 |
| W3 240×160 dense 1:1 (rho 1) | 11.16 → 3.20 | 0.256 → 390 | **0.256 → 390** | 0.256 → 332 | 0.131 → 609 |
| W5 20-layer overdraw bilinear (19 fail) | 2.74 → 13.0 | 0.507 → 197 | **0.270 → 370** | 0.270 → 315 | 0.257 → 311 |
| W4 1,000 × 4×4 tris untextured | 7.5 cyc/px → 4.75 | 1.625 → 61.5 (tri-rate bound) | 1.388 → 72.0 | — | — |

Peak (quad-aligned, rho = 1, 4 lanes): **4 px/clk = 400 Mpx/s at 100 MHz** (340 @85), the lane limit.
The rho-0.5 columns are the honest numbers for the repo's geometry: **197 Mpx/s at v1.0-rc, 370 Mpx/s
at v1.0 with span skipping**, against Pinedra's published 200 Mpx/s @ 100 MHz / 250 Mpx/s @ 125 MHz.
Estimated 240×160 frame times at 100 MHz: ~0.10 ms (≈ 10,000 fps) dense, ~0.104 ms with span on the
rho-0.5 bench rect.

### 5.2 Triangles

| Config | screen-space 4×4 tris | with fixed xform | with 44-word vertex shader |
| --- | ---: | ---: | ---: |
| v0.7 measured @35.65 MHz | 0.594 M/s | — | — |
| v0.8 as written (measured 60 cyc/tri @35.65 → @100 MHz; xform est. 90 / 216 cyc/tri) | 1.67 M/s | 1.11 M/s | 0.46 M/s |
| **v1.0 N=4 Q=1 @100 MHz** | **~7.7 M/s (13 cyc/tri)** | **~2.0 M/s (51 cyc/tri)** | **~1.4 M/s (70 cyc/tri)** |
| v1.0 @85 MHz | 6.5 M/s | 1.67 M/s | 1.21 M/s |

Pinedra publishes ~0.8 M tris/s (hardware float setup, T&L on the ARM). v1.0 beats it by ~1.7×
with our vertex shader running and by ~5–10× with host-transformed screen-space triangles.

### 5.3 Texel rate and memory

| | Pinedra | v0.7 measured | v1.0 target (est.) |
| --- | ---: | ---: | ---: |
| Bilinear texel reads | 0.80 G/s | 0.0117 G/s | **1.6 G/s** (4/px × 400 Mpx/s) |
| Cache hit rate | not published | no cache | 98.6 % of texels on chip on the bench stream (replay) |
| Texture memory traffic | not published | 64 bit/px | ~0.9 bit/px (0.007 lines/px) |
| Frame-buffer writes @400 Mpx/s | — | on-chip | 800 MB/s (external burst) |

### 5.4 Resources (est.)

| Config | FF | LUT4 | DSP | DP16KD |
| --- | ---: | ---: | ---: | ---: |
| v0.7 measured | 6,474 (8 %) | 10,135 (12 %) | 71 (46 %) | 76 (37 %) |
| v1.0-rc N=4, TBR, external FB, no span | ~21,000 (25 %) | ~20,000 (24 %) | ~84 (54 %) | ~42 (20 %) |
| **v1.0 N=4, TBR, external FB, + span** | **~22,500 (27 %)** | **~21,500 (26 %)** | **~94 (60 %)** | **~42 (20 %)** |
| v1.0 on-chip 4-bank FB variant (240×160) | ~21,000 (25 %) | ~20,000 (24 %) | ~84 (54 %) | ~176 (85 %) |
| alt N=8, TBR, external FB | ~38,000 (45 %) | ~36,000 (43 %) | ~124 (79 %) | ~60 (29 %) |

Basis: per lane ≈ 2,600 FF + 2,000 LUT + 12 DSP (DDA 280 FF/400 LUT, 2×uvdiv 1,632 FF, pipe +
sideband ~750 FF, bilerp 9 + shade 3 DSP); shared: 4 line regs 0.5k FF; tilebuf 8 DP16KD ping-pong
+ 2 valid bitmaps; tex_cache 8 DP16KD; bin pool 16 DP16KD; descriptor ring + cmd FIFO 2;
shader_simd frag 4×768 FF + 12 DSP; vertex SIMD 3×768 FF; rest ~6k FF. P8 adds `attr_seed`
(5 × 24×16 mults = 10 DSP, ~1.2k FF, one pipelined 40/24 divider).

For scale: Pinedra core 1.6.2 reports **41,305/41,910 ALMs (99 %), 112/112 DSP, 553/553 RAM blocks
(≈ 5.7 Mb)** on Cyclone V SE — our v1.0 estimate is roughly **¼ of its logic, ¾ of its DSP and
1/7 of its BRAM**, because the per-pixel path replaces 30 interp DSPs and the frame buffer leaves
the chip. The reference design includes features we defer (2 texture stages, mip/trilinear,
MSAA, 24-bit depth + stencil, 2048² textures).

---

## 6. Staged plan (prioritised)

Effort is in engineer-days for one engineer familiar with the codebase. "Gain" is vs the previous
row, measured against the §5 model. Every step ends with the same gate: **all existing suites bit-exact
against the v0.8 core** (`make diff-v1`) plus `bench` / `bench2`.

Milestones: **v1.0-rc** = P0–P7 (4 lanes, TBR, 100 MHz: 197 Mpx/s on rho-0.5 geometry, 390 Mpx/s
dense, 7.7 M tris/s, 1.4 M tris/s with the vertex shader). **v1.0** = v1.0-rc + P8 (span skipping:
370 Mpx/s on rho-0.5 geometry, same 400 Mpx/s peak) + P9.

| # | Step | Effort | Risk | Expected gain (est.) | Verification |
| --- | --- | ---: | --- | --- | --- |
| **P0** | Freeze baseline: `make host-route` on v0.8; add `bench2.cpp` (W1–W5 + shader scene, CSV out); add `make test-v1 / diff-v1` scaffolding | 1 d | low | measurement only | v0.8 map/route numbers recorded; bench reproduces 291,726 / 48,087 / 60 / 77.3 |
| **P1** | `cmd_fifo` (16×384) + push/pop in `dash_host` + **write forwarding** (no drain) + 2-context front end | 2–3 d | low | tris 60 → ~22 cyc (2.7×); small-tri 0.59 → 1.6 M/s @35.65 MHz (4.5 @100) | `bench` small-tri rows; new 100k random back-to-back test diffed vs legacy; `host-test` |
| **P2** | Stall-free bilinear lane: `fg_pipe` LANES=1 (existing `interp16`/`uvdiv` inside, now pipelined) + `tex_fetch` line regs + `tex_cache` + `mem_if` tagged queue; `bilerp3`/shade/blend rewrites | 6–8 d | medium | **12.155 → ~2.05 cyc/px (6×)**: 2.93 → ~17 Mpx/s @35.65 MHz (49 @100); removes the slow FSM | texture suite bit-exact; `bench` bilinear row; random memory latency 2..12 ticks; cache replay vs RTL hit counters |
| **P3** | Timing closure: register fast/slow combine, shade, blend; per-stage enables; register `clip` `*`/`/` | 4–6 d | medium | clock **35.65 → 80–100 MHz (2.2–2.8×)** → bilinear ~49 Mpx/s | `v1-route` 3 seeds @100 MHz; sim cycle counts unchanged; worst-path report |
| **P4** | TBR: `binner` + `tilebuf` (valid bitmap, ping-pong) + `tile_wb` + external 128-bit FB + `gpu` v1 top | 8–12 d | high | enables lanes and 720p; `clear` 38,401 → ~0 cyc; drops 34 DP16KD depth; fill rate unchanged at 1 lane | all demos/frames bit-identical; bin-overflow stress (1 tile, 100k tris); tile-order alpha tests; `test720` |
| **P5** | `dda16` interpolators (bit-exact), swapped in at LANES=1; `raster_quad` written in parallel | 5–7 d | medium | frees ~30 DSP and 34 cycles of latency (prerequisite for 4 lanes); rate unchanged | `dda16` vs `interp16` unit test 200k random cases exact; `diff-v1` every frame; `bench` |
| **P6** | `raster_quad` Q=1 (4 cand/clk, tile-clipped) + `fg_pipe` LANES=4 + 4-bank tile writes | 6–8 d | medium-high | **v1.0-rc**: 49 → **197 Mpx/s @100** on rho 0.5 (390 dense); 7.7 M tris/s; 4 texels/px from cache | raster mask vs `raster` (100k random tris, tie-break edges, both windings); `diff-v1` all frames; `bench` W1–W5 |
| **P7** | `shader_simd` (4-lane frag, 3-lane vertex) + parallel divide + `xform`/`clip` pipelining | 6–8 d | medium | vsh 216 → ~58 cyc/tri (0.46 → 1.43 Mtris/s); fsh from a 44+ cyc/px stall to full 4 lanes | `shader-test` bit-exact (pass/tint/invert, textured), `demo10` frame hashes, xform model test |
| **P8** | Conservative span skipping + `attr_seed` row re-seed | 8–10 d | medium-high | **v1.0**: rho-0.5 fill 197 → **370 Mpx/s @100** (3.7 px/clk); dense geometry unchanged | raster mask equivalence with `--span` on/off (100k tris); `attr_seed` vs `interp16`; `bench` W1/W2/W5; `diff-v1` |
| **P9** | v1.0 hardening: full regression, 720p, route seeds, evidence/v1.0, docs, review | 6–8 d | low | release | `make test` + `test-v1` + `diff-v1` + `v1-route` all green; evidence written |

Suggested landing order: P0→P1→P2→P3 gives 6× × 2.5× ≈ 15× on bilinear (2.93 → ~49 Mpx/s) with a
small blast radius; P4→P5→P6 reach the v1.0-rc milestone (197 Mpx/s on rho 0.5, 390 Mpx/s dense,
4 lanes, 100 MHz); P7 restores the shader path; P8 turns 197 into 370 Mpx/s on rho-0.5 geometry
(**v1.0**); P9 releases. Total ≈ 55–75 days. P4 and P5 are independent (two engineers can overlap).
If P8 under-delivers, the P8-alternative is LANES=8/Q=2 (§4.3); if 125 MHz closes easily, P8's
number scales to ~460 Mpx/s.

---

## 7. Risks and mitigations

| Risk | Likelihood | Impact | Mitigation |
| --- | --- | --- | --- |
| 100 MHz does not close on 85F-6 | medium | high | P3 targets 85 MHz floor; 4 lanes + span @ 85 = 315 Mpx/s still beats Pinedra@125 (250); -8 speed grade (same package) or a larger part (GW5A-138 / XC7A100T) as fallback |
| DSP over budget at N=4 (est. 84 DSP = 54 %, 94 with span) | low-medium | medium | DDA removes 30 DSP per lane-set; bilerp 3 mult/ch; move `shade`/`blend` to LUT mults; if the shader SIMD mults over-allocate, decompose 24×24 into 18×18 partial products explicitly |
| Span skipping drops pixels or the DDA row re-seed is off by one | medium | high | span is conservative culling only — the coverage mask stays the sole authority; `attr_seed` unit-tested against `interp16` for every pixel of 100k random triangles; `--span` on/off equivalence test; `diff-v1` |
| Bin pool exhaustion / tile-list overflow | medium | medium | linked list + shared pool (no per-tile bins), overflow → direct fallback pass for remaining triangles; stress test; at 720p move lists to external memory |
| Tile-buffer RAW hazards (overlapping triangles, alpha) | medium | high | forwarding CAM (7 entries/bank) + randomised triangle-order diff test against legacy; bring-up drain mode |
| Cache / memory latency bugs (ordering) | medium | high | tagged response FIFO, random-latency bench, per-request slot tags, RTL hit/miss counters vs `cache_model.py` |
| Bit-exactness drift (DDA, bilerp3, blend3) | medium | high | every rewrite is integer-algebra identical; unit tests vs the old modules; `diff-v1` on every recorded frame + 100k random commands |
| Fragment shader variable latency | medium | medium | in-order sideband FIFO; start with fixed max-latency padding (64 NOPs) then switch to FIFO |
| External FB bandwidth (800 MB/s @ 400 Mpx/s) | medium | high (system level) | 128-bit bursts; 240×160 on-chip 4-bank config as the no-DDR demonstration; document required SDRAM bandwidth |
| BRAM pressure (4-bank on-chip FB = 176/208) | medium | low-medium | default to external FB; on-chip only for 240×160; else shrink bin pool |
| LUT congestion at 4 lanes (muxes around texel select) | medium | medium | register between line registers and the texel crossbar; fall back to 4-texel lines if the 8:1 muxes dominate; larger part if needed |
| Clip/xform still serial | low | medium | P7 handles; note `clip` combinational `*`/`/` already flagged in README; register with an iterative 6-cycle path |

---

## 8. Verification and benchmark plan

1. **Golden model kept**: `gpu.sv` (v0.8) stays untouched at the repo root; the v1 sources live
   in `v1/` and export `module gpu` with the identical port list, so `frame.cpp`, `res480.cpp`,
   `texture.inc`, `shader_test.cpp`, `clip_test.cpp`, `xform_test.cpp`, `host_test.cpp` and
   `bench.cpp` all compile unchanged against either core.
2. **`make test-v1`**: the same suite list as `make test`, built from `v1/` at 240×160, 640×480,
   1280×720. `make diff-v1`: runs both cores and compares every framebuffer/readback byte
   (bit-exact) plus the demo frame SHA-256 ranges (480..719, 800..879).
3. **`make bench2`** (`bench2.cpp`): W1–W5 of §5.1, small-triangle batch (with and without xform
   and the 44-word vertex shader), a fragment-shader scene, plus a CSV line per workload for
   tracking. Accept criteria per step: no regression on any earlier row, the §5 numbers within
   ±15 % (the estimates are the target, not the contract).
4. **Unit tests**: `dda16` vs `interp16` (200k random triangles/pixels, exact, incl. rho<1 slivers
   and bbox extrapolation); `raster_quad` mask vs `raster` valid at the same pixel centres
   (100k random triangles, 11-bit coords, both windings, tie-break edges); `bilerp3`/`blend3` vs
   the originals; `tex_cache` hit/miss counters vs `cache_model.py` for the bench stream.
5. **Memory tests**: random response latency 2..12 ticks and out-of-order tags; long bursts; the
   existing fixed-4-tick model as the degenerate case.
6. **Synthesis/timing**: `v1-map` (Yosys ECP5, `check -assert`), `v1-route` (nextpnr-ecp5
   LFE5U-85F, CABGA381, speed 6, `--freq 100`, seeds 1–3), record FF/LUT/DSP/DP16KD and Fmax in
   `evidence/v1.0/`; no unconstrained internal paths assertion.
7. **Binning tests**: 100k triangles into one tile, interleaved alpha, depth ties, triangle order
   reversed (must match immediate-mode pixels exactly).

---

## 9. Deliberately deferred (not v1.0)

Mipmaps/trilinear (cache works at all scales; magnification coheres even better), 2× MSAA, 24-bit
depth + stencil (tile buffer word is 32 bit: 16+16 today, upgradeable to 24+8 by widening the
word), second texture unit, 2048² textures (the line cache is texture-size agnostic but a 64-entry
cache starts thrashing beyond ~128 wide textures — solve with a 2D block cache), tile-load path
for non-cleared frames, SIMD rasterisation, and any change to the shader ISA.

---

## 10. Assumptions, calibration, how to reproduce

- `python3 perf_model.py` reproduces the table above and re-checks the model against the
  measured v0.7 numbers (within 0.05 cyc/px: 48,086 vs 48,087; 291,806 vs 291,726; the small-tri
  bilinear row's slow-path term is not modelled per-tri because the v0.7 bench's 77.3 cyc/tri is
  dominated by the same 44-cycle drain).
- `python3 cache_model.py` replays the bench UV stream (exact linear UV, floor rounding; the RTL's
  `interp16`+`uvdiv` produce the same floor values) and validates the DDA identity.
- Assumptions in the cycle model: per-triangle front-end = 4 setup + 2 bin + 3 per extra
  tile-touch (+38 fixed xform / +57 vsh44); raster candidates = bbox area, quads tile the bbox;
  lanes are quad-positional, so pixel rate = 4·rho px/clk for N=4/Q=1 (8·rho for the N=8/Q=2
  alternative); span skipping replaces quad count by `min(bbox/4, covered/4/0.95)`; cache misses
  cost ≤ 0.05 cyc/px (justified by the 0.007 lines/px replay); no tile-clear cost (valid bitmap);
  writeback hidden by ping-pong.
- Clocks are post-route nextpnr estimates for LFE5U-85F CABGA381 speed 6, not physical
  measurements. All v1.0 figures are estimates until P0–P9 produce evidence.
