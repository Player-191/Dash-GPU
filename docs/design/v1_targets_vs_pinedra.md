# Dash-GPU v1.0 target metrics vs Pinedra GPU — summary scorecard

Sources: Pinedra = https://pinedra.ai/specifications/ (specification page; the numbers below are
from that page's "At a glance" section as returned in search results — the direct page fetch failed
in this environment, so treat the wording as reported, not re-read) and the pinedra-gpu GitHub
release v1.6.2; 125 MHz from the vendor's update notes. Dash v0.7 = `evidence/v0.7/perf.txt` +
`evidence/v0.7/route.txt` (measured in simulation + nextpnr estimate). Dash v0.8 = the same bench
re-run on the v0.8 RTL in a private copy (`v08_bench_rerun.txt`) — identical cycle counts; v0.8 has
no map/route yet. **All Dash v1.0-rc / v1.0 figures are estimates** from `perf_model.py` /
`cache_model.py` (see `v1_perf_plan.md` §5 and §10).

- **v1.0-rc** = P0–P7 of the plan: 4 fragment lanes, 32×32 tile-based renderer, DDA interpolators,
  line cache, command FIFO, 100 MHz on LFE5U-85F-6.
- **v1.0** = v1.0-rc + P8 (conservative span skipping) — the step that turns rho ≈ 0.5 geometry from
  parity into a clear win — + P9 hardening.

## Scorecard

| # | Metric | Pinedra (published) | Dash v0.8 (measured) | Dash v1.0-rc (est.) | **Dash v1.0 (est.)** | Verdict at v1.0 |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | Device | Cyclone V SE 5CSEBA6 (DE10-Nano); **41,305 / 41,910 ALM (99 %), 112/112 DSP, 553/553 RAM** | LFE5U-85F-6 CABGA381: 6,474 FF, 10,135 LUT, 71 DSP (46 %), 76 DP16KD (37 %) | ~21 k FF (25 %), ~20 k LUT (24 %), ~84 DSP (54 %), ~42 DP16KD (20 %) | ~22.5 k FF (27 %), ~21.5 k LUT (26 %), ~94 DSP (60 %), ~42 DP16KD (20 %) | **fits with headroom** (≈ ¼ logic, ¾ DSP, 1/7 BRAM of Pinedra) |
| 2 | Core clock | 100 MHz; 125 MHz after update | 35.65 MHz post-route (v0.7, before shaders; v0.8 unmapped) | 100 MHz (85 floor, 125 stretch, 85F-6) | 100 MHz | **2.8×** (beat at 100; parity at 125†) |
| 3 | Fragment lanes | 2 px/clk | 1 candidate/clk; bilinear 0.082 covered px/clk | 4 lanes (quad-positional, Q=1) | 4 lanes + span raster | **2×** lane width |
| 4 | Bilinear fill, peak (rho = 1, full quads) | **200 Mpx/s @100, 250 Mpx/s @125** | 2.93 Mpx/s | **400 Mpx/s @100** (340 @85) | **400 Mpx/s @100** | **beat 1.6–2.0×** |
| 5 | Bilinear fill, bench rect (rho = 0.5) | not published (its 2 px/clk is also a peak figure) | 2.93 Mpx/s (12.155 cyc/px) | 197 Mpx/s @100 (168 @85) — parity | **370 Mpx/s @100** (315 @85) | **beat ≈1.85× vs its 200 Mpx/s @100** |
| 6 | Nearest / untextured fill | 200–250 Mpx/s | 17.79 M covered px/s | 400 Mpx/s (rho 1) | 400 Mpx/s | **beat 1.6–2.0×** |
| 7 | Depth-rejected overdraw | not published | 13.0 Mpx/s (2.74 cyc/px) | 197 Mpx/s | **370 Mpx/s** | **~28×** vs today |
| 8 | Texel read rate | **800 M texel/s** from cache | 11.7 M/s (no cache) | 1.6 G/s from cache, 4/px; 0.9 bit/px from memory | 1.6 G/s | **2×** |
| 9 | Triangles/s, screen-space (host T&L) | 0.8 M/s (HW float setup) | 0.594 M/s untext, 0.461 M/s bilinear (measured @35.65) | **7.7 M/s** (13 cyc/tri @100) | 7.7 M/s | **~10×** |
| 10 | Triangles/s with HW vertex shader | n/a (T&L runs on the ARM) | ~0.46 M/s if the vsh path is enabled (est. 216 cyc/tri @100) | **~1.4 M/s** (SIMD vsh, 44-word program, 70 cyc/tri) | ~1.4 M/s | **beat 0.8 M/s** |
| 11 | Clear | not stated | 38,401 cyc (1 px/clk) | ~0 cycles (tile valid bitmap; background folded into writeback) | ~0 | win |
| 12 | Frame-buffer / depth | RGBA8888, 24-bit depth + 8-bit stencil, up to 2048², 1080p out; DDR3, tile-based 32×32 | RGB565 + 16-bit depth on chip; 1280×720 tested with an external-FB hole | RGB565 + 16-bit depth in a 32×32 tile buffer (4 banks, ping-pong); external 128-bit burst FB for > 240×160 | same | **behind on format** (16-bit, no stencil) |
| 13 | Anti-aliasing | 2× MSAA + alpha-to-coverage | none | none | none | **behind** (deferred) |
| 14 | Texture features | 2 stages; nearest/bilinear/trilinear + mipmaps; 2048²; texture cache | 1 stage, nearest/bilinear, ≤ 256², no cache | 1 stage bilinear + 8-texel line cache (~99 % texel hit on the bench stream, replay) | same | **behind on features**, ahead on measured cache efficiency (unproven in RTL) |
| 15 | Programmable shaders | none (fixed function, OpenGL ES 1.1 class) | programmable vertex + fragment, scalar 24-bit ISA | programmable, **4-lane SIMD fragment / 3-lane SIMD vertex**, same ISA | same | **lead** |
| 16 | Geometry clipping | guard band, no x/y clip on host | `clip.sv` (near plane + viewport, 12 tris out), combinational dividers | same, pipelined | same | parity |
| 17 | Memory / board | on-chip tile + DDR3 command ring and FB | 114-pin register bus, 240×160 on-chip FB | register bus + 128-bit burst port; needs ~740–800 MB/s for FB writes at 370–400 Mpx/s | same | system-level requirement |

† 125 MHz on LFE5U-85F-6 is a stretch: if it does not close, 4 lanes + span at 85 MHz is 315 Mpx/s
and still beats Pinedra's 250 Mpx/s; the -8 speed grade or a larger part (Gowin GW5A-138,
Artix-7 XC7A100T) is the fallback.

## Reading the table

- **Where v1.0 wins:** fill rate (400 Mpx/s peak; 370 Mpx/s on the v0.7 rho-0.5 bench workload
  once span skipping lands), texel throughput (1.6 G/s from the line cache, 2× Pinedra, and the
  cache removes the 4-request stall), triangle rate (7.7 M/s screen-space, ~1.4 M/s with our
  vertex shader running vs 0.8 M/s setup-only), clear cost (~0) and a much smaller footprint
  (≈ ¼ of Pinedra's logic, 1/7 of its BRAM on a comparable FPGA).
- **Where Pinedra is ahead:** feature surface — two texture stages, mipmaps/trilinear, MSAA,
  24-bit depth + stencil, RGBA8888, 2048² textures, a mature OpenGL driver, and it is a shipped
  bitstream (physical). Dash v1.0 trades those for programmable shaders and a leaner design.
- **Like-for-like caveat:** the two designs optimise different things (Pinedra: fixed-function,
  T&L on an ARM, 99 % of a small FPGA; Dash: programmable shaders, larger part, external FB
  option). The headline claim should be **px/s, tris/s and texel/s at the same clock class on a
  like-for-like benchmark** (`bench2.cpp`), not feature parity.
- **What must hold for the scorecard to be true:** 100 MHz post-route on 85F-6 (P3), the 4-lane
  quad pipeline with exact DDA interpolation and TBR (P4–P6), span skipping lifting rho-0.5
  geometry from 197 to 370 Mpx/s (P8), and the line-cache hit rate measured by replay (98.6 %).
  Each has a named verification step in `v1_perf_plan.md` §6 and §8; if P8 under-delivers the
  alternative is LANES=8/Q=2 (311 Mpx/s at 80 MHz).
- **Honesty note:** every v1.0 number above is an analytic estimate (model calibrated to the v0.7
  measurements to within 0.05 cyc/px) plus a deterministic cache replay. Only the v0.7/v0.8 columns
  are measured, and the v0.7 clock is a nextpnr estimate, not a physical measurement.

## First move

**P2 — make the bilinear pixel path stall-free** (fixed-latency lane + per-quad texel line
registers + line cache + tagged memory queue; fold in the small P1 command FIFO). It is the single
highest-leverage change: it removes 10.155 of the 12.155 cycles/px (≈ 6× on bilinear fill —
2.93 → ~17 Mpx/s at today's 35.65 MHz, ~49 Mpx/s once P3 reaches 100 MHz), it is the data path that
every later step (TBR, 4 lanes, span) multiplies, and it changes no arithmetic — every existing
texture test must stay bit-exact, which is the cheapest possible correctness gate.
