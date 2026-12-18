# Dash-GPU version history

## v0.9 development · performance + verification (in progress)

- **Pipelined bilinear back end** (swarm prototype, integrated): overlaps the next
  pixel's depth check and 4 texel requests with the previous pixel's responses,
  filter, shade and write; **12.155 → 4.391 cycles per covered pixel (2.77×)**,
  bilinear fill 2.93 → 8.12 Mpx/s at 35.65 MHz; small bilinear triangles
  77.3 → 68.7 cycles. All tests bit-exact, v0.5 frame hashes unchanged.
- **Fuzz verification** — 200-case randomized differential test vs CPU golden
  (fuzz_test.cpp): found a genuine bug — the fragment shader restarted on its
  own done pulse, so every pixel after the first used the previous pixel's
  output. Fixed (start gated by !busy && !done); **200/200 FUZZ PASS** after.
- **Adversarial review fixes** — clip projection clamps instead of wrapping
  24-bit at 1280×720; near-plane crossing attributes saturate to 0..65535;
  shader uniform writes limited to u0..u19 and blocked while busy; PC 63
  fall-through terminates.
- **Imported model demo** — assets/spot.obj (Spot, CC0) + tools/obj_import.py /
  tex_import.py → assets/spot_mesh.h, scene 11 (make demo11), 2,930 v /
  5,856 tris textured through the clipper + bilinear path.
- **Swarm design docs** — docs/competitor/pinedra.md, docs/design/v1_perf_plan.md,
  v09_game_compat.md, bilinear_pipeline_prototype.md, model_demo.md,
  docs/review/v08_review.md.

## v0.8 development · Programmable GPU architecture (core complete)

- Added `shader_core.sv`: 24-bit shader ISA (MOV/ADD/SUB/MUL/MAD/MIN/MAX/HALT),
  64-word program memory, 32×24-bit Q12.12 register file, host uniform banks.
- Added programmable vertex shader in `xform.sv` (clip from R8..R11, light
  from R12), programmable fragment shader in `gpu.sv` (R0 light, R1..R3 RGB,
  R8..R10 out), `vsh_en`/`fsh_en` and entry selects per draw, and 5-bit
  uniform addressing (u0..u19).
- Hardware lighting: vertex-shader-computed per-vertex light replaces host
  light inputs.
- Widened the raster and interpolators to 11-bit coordinates for 1280×720;
  added `make test720` (passes clear/clip and texture suites).
- Added `shader_test.cpp` to `make test`, a standalone Rust assembler
  (`tools/shader_asm.rs`) with `tools/progs/demo.s` (44 words recorded in
  `evidence/v0.8/demo_prog.hex`), and shader demo scene 10 (`make demo10`).
- Added hardware clipping (`clip.sv`): homogeneous near-plane clip, perspective
  project, viewport rectangle clip with interpolated attributes
  (uw/vw/iw/depth/light); gpu loops over up to 12 emitted triangles.
  `clip_test.cpp` added to `make test` (trivial accept bit-identical; viewport
  and near-plane clip match a float reference within edge tolerance; fully
  outside triangle draws nothing). v0.8 feature list is now complete.
- Still open: SIMD execution, shader-compiler optimisation, clipper
  divider area/timing, ECP5 map/route for the added cores.

## v0.7 development · High-performance architecture (in progress)

- Added **early depth rejection** for bilinear draws: the old depth is read
  before any texel request. Depth-failed overdraw falls from 10.18 to 2.74
  cycles per covered pixel. [Benchmark](evidence/v0.7/perf.txt)
- **Split the slow SHADE stage** into filter and light-modulation registers:
  post-route ECP5 clock estimate rises from 26.10 to 35.65 MHz (seed 1) for
  one extra cycle per passing bilinear pixel (11.17 → 12.16).
- Added \`bench.cpp\` (\`make bench\`): cycle counts for clear, untextured,
  nearest, bilinear, alpha blend, depth-failed overdraw and small-triangle
  batches; measured rates 594k tris/s untextured and 461k tris/s bilinear
  at 35.65 MHz.
- Added \`host.sv\` (\`dash_host\`) with a 32-bit register bus (114 top-level
  pins instead of 386) and \`host_test.cpp\`; \`make test\` includes the bus
  test. **ECP5 route completes**: 6,474 FF, 10,135 comb, 76 DP16KD, 71
  MULT18X18D, 114 I/O, 35.65 MHz post-route. [Route summary](evidence/v0.7/route.txt)
- Added three large-workload demos (\`make demo7\`, scenes 6-8): a
  4,608-triangle textured torus, a 20-layer overdraw scene (19 farther
  layers rejected by early depth), and nine animated textured cubes.
  [Demo evidence](evidence/v0.7/demos.txt)
- Still open for v0.7: parallel raster/fragment units, command queue,
  texture cache, burst memory interface.

## v0.6 simulation · [Texture mapping and 16-bit memory architecture](https://github.com/Player-191/Dash-GPU/commit/823aaf4edcdc79c0ba346d8944d82044092ad120)

- **Changed** — Added a perspective-correct textured fragment path: per-vertex
  U/w, V/w and 1/w encoding, five 16-stage interpolators, two 16-stage 24/8
  UV dividers, nearest and bilinear RGB565 sampling, repeat/clamp addressing,
  interpolated light modulation, 4-bit alpha blending and 16-bit depth.
  Texels are fetched through an external request/response port; the simulation
  memory answers four ticks after a request. [Evidence](evidence/v0.6/results.txt)
- **Changed** — Raster vertices, edges and weights widened to 10 bits;
  framebuffer size is a module parameter (640 × 480 built and tested with
  `make test480`). Depth clears to 0xFFFF. Framebuffer and depth buffer use
  one read and one write port so they map to 76 DP16KD blocks.
- **Performance** — Untextured and nearest draws keep a one-pixel-per-clock
  static path (the v0.5 scan rate); bilinear draws use a multi-cycle back end
  that pauses raster scanout (about 8–10 clocks per covered pixel).
- **Checked** — The full v0.5 suite still passes and reproduces the recorded
  cube, sunset, left and right hashes. A new bit-exact texture suite passes at
  240 × 160 and 640 × 480 (nearest/bilinear perspective, wrap/clamp, alpha,
  16-bit depth). Six new demos rendered 480 frames. [Demo evidence](evidence/v0.6/demo.txt)
- **Virtual fit** — Yosys ECP5 map: 76 DP16KD, 72 MULT18X18D, 6,120
  TRELLIS_FF, 5,216 LUT4, 1,888 CCU2C, 0 problems. nextpnr-ecp5 could not
  place the 386 top-level I/O bits on the 365 available pins
  (`TRELLIS_IO 386/365 105%`), so v0.6 has no route or clock estimate.
  The 72 multipliers are the main resource cost of bilinear filtering and
  interpolation; a shared multiplier datapath is v0.7 work.
- **Still missing** — Texture cache, external framebuffer memory, variable
  latency memory interface, host-side clipping, mipmapping, stencil, physical
  validation. Depth is 16-bit and interpolated linearly in screen space from
  host-supplied 1/w-linear values.

## v0.5 simulation · [Lighting and depth pipeline](https://github.com/Player-191/Dash-GPU/commit/10cb9d83858496f11c5c5ab0f68229bb11206e62)

- [Six animated demos](https://github.com/Player-191/Dash-GPU/commit/067a09feeadd9a6d0b997c84c53fa532591fbf4e) rendered 480 frames. All three virtual routes met the 25 MHz internal target. [Evidence](evidence/v0.5/demo.txt)
- Added a [Rust crossing test](rust/driver.rs) with a C++ bridge. Both drivers matched across 153,600 pixels. Forced relinking after Rust builds to avoid stale binaries. [Results](evidence/v0.5/rust.txt). No speed benchmark or hardware change.