# Dash-GPU — gaming-first FPGA GPU

**Gaming first:** Dash-GPU is built to natively run real games (Quake 1/2/3 by
v1.2); see [docs/ROADMAP.md](docs/ROADMAP.md). This README section still
opens with the v0.6 summary, followed by v0.7/v0.8 development notes.

![Six simulated scenes](evidence/v0.6/scenes.svg)

Native 240 × 160 frames from the v0.6 demo reel, shown as 2× nearest
enlargements. The host generates geometry, moves the camera, computes
vertex lighting and encodes UV/w. The RTL rasterizes each scene,
interpolates depth, light and perspective-correct texture coordinates,
samples RGB565 textures (nearest or bilinear), tests 16-bit depth, blends
4-bit alpha and writes the framebuffer. The six demos are a rotating
textured cube, a low-poly car, a character model, an architectural room,
transparent overlapping panes and a perspective checkerboard floor.

Run `make demo VERILATOR=verilator-cli` to render 480 PPM files and
`python3 reel.py` to create Dash-GPU-v0.6.mp4 with FFmpeg, libx264,
drawtext and DejaVu fonts. Playback at 20 fps is an editing choice.
[Reproduction and results](evidence/v0.6/demo.txt)

Run `make test VERILATOR=verilator-cli` for the full verification suite.
With the Verilator Python wheel use `VERILATOR=verilator-cli` everywhere
below. [Test results and hashes](evidence/v0.6/results.txt)

## v0.9 development (in progress)

- **Pipelined bilinear back end** — 12.155 → 4.391 cycles per covered pixel
  (2.77×), bilinear fill 2.93 → 8.12 Mpx/s at 35.65 MHz; all tests bit-exact.
- **Verification hardening** — 200-case randomized differential fuzz suite
  (fuzz_test.cpp, 200/200 PASS after fixing a fragment-shader stale-output
  bug); adversarial review findings fixed (clip clamps at large coords,
  near-plane attribute saturation, uniform guards, PC-63 termination).
- **Imported model demo** — Spot (CC0, 2,930 verts / 5,856 tris) via
  tools/obj_import.py + tex_import.py, scene 11 (make demo11).
- **Swarm design docs** — docs/competitor/pinedra.md, docs/design/v1_perf_plan.md,
  v09_game_compat.md, docs/review/v08_review.md; roadmap in docs/ROADMAP.md.

## v0.8 development • Programmable GPU architecture (core complete)

- **Shader ISA and core** — `shader_core.sv`: 24-bit instructions (op, rd, ra,
  rb, rc), 64-entry program memory, 32 × 24-bit signed Q12.12 registers; ops
  NOP, MOV, ADD, SUB, MUL (`(ra*rb)>>>12`), MAD, MIN, MAX, HALT. Uniforms
  u0..u3 → R4..R7, u4..u19 → R16..R31; inputs load into R0..R3; results read
  from R8..R12. Two instances: vertex core in `xform.sv`, fragment core in
  `gpu.sv`.
- **Programmable vertex shader and transform** — per command `vsh_en` /
  `vsh_entry`: `xform.sv` runs the vertex program over the three object-space
  vertices, takes clip (x,y,z,w) from R8..R11 and a per-vertex light from
  R12, then does the 24-bit perspective divide and viewport transform. The
  fixed Q6.12 matrix path remains when the shader is off.
  [xform evidence](evidence/v0.8/xform.txt)
- **Hardware lighting** — the vertex program computes light per vertex
  (clamp(255 − 20·z) in the test/demo program); with `vsh_en` these values
  replace the host `light_a..c` inputs for interpolation.
- **Programmable fragment shader** — `fsh_en` / `fsh_entry` per draw: after
  sampling/filtering (or untextured colour) the fragment core runs with
  R0 = light, R1..R3 = R,G,B and outputs from R8..R10; depth test, 16-bit
  depth, alpha and packing stay fixed-function. Fragment shaders use the
  multi-cycle control path.
- **Shader assembler (Rust)** — `tools/shader_asm.rs` (standalone rustc, no
  crates) assembles `tools/progs/demo.s` (vertex MVP + light program and
  pass-through / tint / invert fragment programs) to 44 24-bit words.
  [Assembled program](evidence/v0.8/demo_prog.hex)
- **1280 × 720 support** — raster widened to 11-bit coordinates/edges/weights
  (max 2047, area2 24-bit, interpolators 40-bit); `make test720` builds and
  runs the clear/clip and texture suites at 1280×720. Framebuffer + depth at
  that size (2 × 1.8 MB) need external memory in hardware.
- **Verification** — `shader_test.cpp` in `make test`: vertex-shader geometry
  equals the fixed transform frame-for-frame; shader light equals the
  modelled host light; fragment pass-through, ×0.5 tint and invert match
  direct renders; textured bilinear + fragment program equals the fixed
  light-255 path. [Shader evidence](evidence/v0.8/shader.txt) ·
  [Full results](evidence/v0.8/results.txt)
- **Shader demo (scene 10)** — three cubes positioned in object space,
  transformed entirely by the vertex shader through a per-frame MVP in
  uniforms, shaded by three fragment programs (texture pass-through, ×0.75
  tint, invert) and vertex-shader light. `make demo10`, 80 frames 800..879.
  [Contact sheet](evidence/v0.8/scenes.svg)
- **SIMD/SIMT evaluation** — v0.8 uses a scalar 24-bit datapath (one
  instruction/cycle, two cores: vertex + fragment); wide SIMD is deferred to
  the performance milestone.
- **Hardware clipping** — `clip.sv`: homogeneous near-plane clip (w ≥ 1/16)
  with rational attribute interpolation, perspective project, then
  screen-space viewport rectangle clip; emits up to 12 triangles per input
  and the GPU loops over them loading clipped vertices/attributes.
  `clip_test.cpp` (in `make test`) checks: trivial-accept frames are
  bit-identical to the unclipped transform; viewport clip and near-plane
  clip match a float reference within edge tolerance (39/786 and 82/710
  boundary-pixel differences); a fully outside triangle draws nothing.
  Attributes interpolate linearly in the correct space; depth/near-far z
  planes are not clipped (host supplies 16-bit depth).
  [Evidence](evidence/v0.8/shader.txt)
- **Still open** — shader-compiler optimisation, combinational-delimiter
  area/timing of the clipper, and ECP5 map/route for the added cores.

## v0.7 development • Parallel architecture (in progress)

This section tracks work toward the v0.7 high-performance milestone.

- **Cycle benchmark** — `bench.cpp` (`make bench`) measures the 240 × 160
  RTL: [evidence/v0.7/perf.txt](evidence/v0.7/perf.txt). Untextured and
  nearest-textured draws run at one candidate per clock. Bilinear costs
  12.16 cycles per covered pixel (four texel requests per pixel, fixed
  four-tick memory response). A batch of 1,000 4 × 4 triangles costs 60
  cycles each untextured (about 44 of which is pipeline drain between
  commands) and 77 cycles textured. Targets: fragment throughput,
  per-command drain, bounding-box overdraw.
- **Early depth rejection** — a bilinear pixel reads its old depth before
  issuing any texel request and skips the fragment when the test fails.
  Depth-failed overdraw drops from 10.18 to 2.74 cycles per covered pixel;
  passing pixels pay one check cycle.
- **SHADE pipeline split** — filtering and light modulation are registered
  separately in the slow path, lifting the post-route clock estimate from
  26.10 to **35.65 MHz** for one extra cycle per passing bilinear pixel
  (11.17 → 12.16).
- **Pin-efficient host wrapper** — `host.sv` (`dash_host`) wraps the core
  with a 32-bit register bus: control, colour, texture base/log2, three
  vertex register sets, read coordinate and pixel/status reads. Top-level
  ports fall from 386 to 114 bits. `make host-test` exercises clear, a
  triangle, status and framebuffer readback through the bus.
- **ECP5 route** — `make host-route` completes on LFE5U-85F CABGA381
  speed 6, seed 1: 6,474 flip-flops, 10,135 combinational cells, 76
  DP16KD (36%), 71 MULT18X18D (45%), 114 I/O cells (31%). Post-route
  internal clock estimate **35.65 MHz** (placement estimate 33.43 MHz).
  The critical path is now the fast-path combine (colour/texture → shade
  → blend → write register). [Route log summary](evidence/v0.7/route.txt)
- **Large-workload demos** — `make demo7` renders three new scenes:
  a 4,608-triangle textured torus, a 20-layer overdraw scene whose 19 far
  layers are rejected by the early depth test, and nine animated textured
  cubes over a checker floor. [Demo evidence](evidence/v0.7/demos.txt) ·
  [Contact sheet](evidence/v0.7/scenes.svg)
- **Measured rates at 35.65 MHz** — nearest/untextured 1 candidate/clock;
  bilinear 2.93 M covered px/s (11.7 M texel reads/s); depth-failed
  bilinear 13.0 M covered px/s; small triangles 594k tris/s untextured,
  461k tris/s bilinear.

Still ahead for v0.7: multiple raster/fragment units, command queue (no
drain between commands), texture cache, burst memory interface and
overlapping the bilinear request phases.

## v0.6 • Texture mapping and memory architecture

### Textured fragment path

Each textured draw supplies per-vertex `uw`, `vw` (16-bit, U/w and V/w
encoded in 8.8 fixed point) and `iw` (8-bit, 255/w), plus the texture
base, log2 size (1..256 square), wrap mode (repeat or clamp), filter
(nearest or bilinear), 4-bit alpha and blend enable. Five 16-stage
interpolators share the raster weights for depth, light, `iw`, `uw` and
`vw`. Two 16-stage 24/8 dividers recover U and V in 8.8 fixed point.
The host encodes a vertex as:

- `U_fix = round(u * 256) mod 65536` (u in texels, below 256)
- `iw = clamp(round(255 / w), 0, 255)`
- `uw = (U_fix * iw + 128) >> 8`, and likewise for `vw`, `V_fix`

The RTL computes `Nu = floor(Σ w_i·uw_i / area2)`,
`D = floor(Σ w_i·(iw_i << 8) / area2) >> 8`, then
`U = D ? floor((Nu << 8) / D) : 0`, and likewise for V.
`U >> 8` is the texel index and `U & 255` the 8-bit fraction.
Nearest sampling reads the texel at `(u, v)` after wrapping or clamping.
Bilinear sampling reads the four neighbours and blends with the
documented fixed-point rounding:
`top = c00·(256-fu) + c10·fu`, `acc = top·(256-fv) + bot·fv + 32768`,
result `acc >> 16`. Texels are RGB565 expanded to 8-bit channels by bit
replication. Interpolated light scales each channel with the existing
round-to-nearest /255 multiplier; 4-bit alpha blends with
`out = (src·a5 + dst·(16-a5) + 8) >> 4` where `a5 = 16` for alpha 15.

Depth is 16-bit and clears to 0xFFFF. Depth, light and texture
interpolation are all enabled by `smooth_en=1` for textured draws; with
`smooth_en=0` depth stays constant and light 255 as in v0.5, while the
UV/1/w interpolation for `tex_en=1` still uses the vertex values.
Untextured draws still use `color` and the same light path as v0.5,
pixel-identical (existing cube, light and sunset hashes are unchanged).

### External texture memory

Texels come from a request port: `tex_req`, `tex_addr[17:0]`, accepted
with `tex_ok`, and answered in order on `tex_rsp`/`tex_data[15:0]`.
The simulation memory model serialises requests and answers each one
four ticks after it is presented; the stage alignment assumes that fixed
latency. Two of the demos (and all texture tests) exercise arbitrary
wrap/clamp and bilinear fetches; there is no texture cache yet, and a
real memory with variable latency would need a response queue.

### Throughput paths

Untextured and nearest-textured draws use a static pipeline that accepts
one covered pixel per clock, the same rate as the v0.5 scan. Bilinear
draws use a multi-cycle back end that issues four texel requests and
pauses raster scanout while it waits; measured throughput is roughly one
pixel per 8–10 clocks. The v0.6 demos use bilinear filtering throughout.
Parallel fragment processing and texture caching are v0.7 work.

### Resolution and memory

The raster core now uses 10-bit vertices, edges and weights (twice the
largest box area is 2,093,058 < 2^21). `W` and `H` are module
parameters; `make test480` rebuilds the GPU at 640 × 480 and runs the
texture and clipping suite at that size. The framebuffer and 16-bit
depth buffer each use one synchronous read port and one write port, so
Yosys inferred 76 DP16KD blocks (`mapping memory gpu.pixels/zbuf via
$__DP16KD_`). At 640 × 480 the internal buffers alone would need
600 KiB + 600 KiB, which does not fit on-chip; an external framebuffer
interface is still open work.

## Synthesis and virtual fit

`make map YOSYS=yowasp-yosys` maps the design for ECP5 with 0 reported
problems (Yosys 0.72):

| Design | DSP blocks | Block RAMs | Flip-flops | LUT4 | CCU2C | Internal clock estimate |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| v0.5 (seed 1 route) | 13 | 57 | 1,100 | — (2,992 comb) | — | 42.10 MHz |
| v0.6 (map only) | 72 | 76 | 6,120 | 5,216 | 1,888 | no route completed |

`make route` did not complete for v0.6: the current top-level port list
needs 386 I/O cells and the fitted device has 365 available
(`TRELLIS_IO 386/365 105%`), so nextpnr-ecp5 stops at I/O placement. This
is the next interface task: a pin-efficient command/data interface such
as a memory-mapped register port or a narrow command FIFO, which a real
board needs anyway. v0.6 has **no** clock estimate, no place-and-route
and no physical measurement. The map numbers are synthesis estimates
only. Evidence: [results](evidence/v0.6/results.txt).

## Verification

`make test` runs the v0.5 suites unchanged (raster coverage, framebuffer
readback, depth, cube, crossing, 100k-triangle stress) plus the new
bit-exact texture suite in `texture.inc`. The texture reference model in
C++ mirrors the RTL integer arithmetic exactly (edge weights, 16-stage
interpolators, 8-bit reciprocal, UV division, RGB565 sampling, shading
and blend rounding), so every framebuffer comparison is exact. Covered:
nearest and bilinear perspective sampling with varying w/depth/light,
wrap and clamp addressing past the texture edge, 4-bit alpha over
textured and untextured destinations, and a one-unit 16-bit depth
difference deciding visibility. The same suite runs at 640 × 480 with
wide (10-bit) coordinates and full-frame clipping. The largest supported
coordinate is 1023.

## v0.5 • Lighting and depth pipeline

![Six simulated v0.5 scenes](evidence/v0.5/scenes.png)

Native 240 × 160 frames in playback order. The host generates geometry,
motion and vertex lighting. The RTL rasterizes each scene and writes the
framebuffer. The six demos cover a ringed planet, rotating cube, crossing
planes, wave mesh, sunset sail and spinning torus.

All three virtual ECP5 layouts passed the 25 MHz internal target.
Final estimates were 42.10, 38.97 and 42.72 MHz. The design uses 13 DSP
blocks, 57 block RAMs, 1,100 flip-flops and 2,992 combinational cells
(seed 1). Pin locations and external timing remain unconstrained.
[Reproduction and results](evidence/v0.5/demo.txt)

### Shading and depth

![Left and right lighting in simulated RGB565 readback](evidence/v0.5/lighting.png)

Two native 240 × 160 framebuffer readbacks side by side, with no scaling.
The C++ host supplies an orthographic mesh and computes ambient plus
directional diffuse light per sphere vertex. The rings have fixed intensity.
The SystemVerilog datapath computes barycentric depth and brightness at
each covered pixel, modulates RGB, and depth-tests before writing RGB565.
See [lighting tests](lighting.inc) and [verification log](evidence/v0.5/results.txt).

Set `smooth_en=1` and provide `depth`, `depth_b`, `depth_c` and
`light_a`, `light_b`, `light_c` with the three vertices at start.
With `smooth_en=0`, depth is constant and light is 255. Connect this new
input explicitly in existing designs. Each interpolator divides the weighted
sum by twice the area, rounding down. Brightness scales RGB by light/255,
rounded to nearest. Both interpolators use a registered sum and eight
division stages. The raster can issue one sample per clock. The next draw
waits for pending writes to drain. This costs latency and extra arithmetic.
No perspective correction, texture mapping, shadows or on-chip light vectors.

### Rust simulation driver

Run `make rust-test VERILATOR=verilator-cli` on Linux with stable rustc,
GNU Make and a C++ compiler. No external Rust crates are required.
[The driver](rust/driver.rs) controls reset, clears, triangle commands,
cycle limits and framebuffer checks through a [C++ bridge](rust/bridge.cpp).
The bridge owns one Verilated model and must be called on one thread.

Run `make rust-compare VERILATOR=verilator-cli` to run both suites and
compare the four crossing frames as little-endian RGB565. All 307,200
bytes matched in the [recorded run](evidence/v0.5/rust.txt).
The cube, planet and random raster drivers still use C++.
The Rust driver was not rerun for v0.6 because rustc is unavailable in the
recording environment.

## v0.4 baseline

A SystemVerilog triangle rasterizer with a 240 × 160 color buffer and an 8-bit depth buffer.

[Version history and limitations](CHANGELOG.md) · [Test results and hashes](evidence/v0.4/results.txt) · [Cube test](cube_test.inc)

![Simulated cube with an orange top and blue and purple sides](evidence/v0.4/cube.png)

**Simulated framebuffer, enlarged 3×.** The host projected eight vertices.
Dash-GPU filled twelve triangles and tested depth. All 72 frames matched
the reference across 36 orientations and two face orders. This preview
shows the first orientation. No physical FPGA was used.

### Reproduce the image

Run `make test` to generate `cube.ppm` and `sunset.ppm`. Compare their
SHA-256 hashes with the test results above. With ImageMagick 6, run
`convert cube.ppm -scale 300% preview.png` to reproduce the enlarged view.

## v0.4 • Raster interface

Pulse synchronous active-high reset first. Pulse start for one rising edge
while busy is low. Supply three unsigned integer vertices (0 through 1023
in v0.6; 0 through 255 in v0.1–v0.5) and 24-bit RGB. Coordinates increase
rightward and downward.
The output is a stream of `(x, y, rgb)` pixels with `valid`/`ready` and
the three vertex weights `wa`, `wb`, `wc` plus `area2` used by the v0.5+
fragment pipelines. Hold ready low to pause a valid pixel. Done pulses
after completion, including for zero-area inputs which produce no pixels.

Both vertex orders work. The engine checks one candidate per unstalled
clock in the bounding box at pixel centers, using top-left edge ownership.
Maximum pixel index is 1022 in v0.6 (254 before) because vertices are
integer boundaries. Setup takes four cycles for nondegenerate triangles.
Scan steps use additions.

## v0.4 • Verification

Five directed and 250 seeded random triangles, random stalls, comparison
of every output location with an independent floating-point coverage test,
duplicate detection and RGB checks. The default v0.4 run passes with 1,266,954 pixel
transfers. Run `make stress` for 100,000 random triangles plus directed tests.
The raster module feeds the framebuffer below.

Dash-GPU is developed in public at https://github.com/Player-191/Dash-GPU.

## v0.2 • Stored frames

The gpu top wraps the rasterizer with a 240 × 160 synchronous RGB565
framebuffer (75 KiB). Issue a clear command first by setting clear and
pulsing start with the background color. It writes 38,400 pixels in
38,400 cycles after acceptance. Set clear low for triangles. Start only
when idle. A reset aborts the command and leaves memory undefined until
the next clear. Coordinates outside the frame are discarded on write.
Drive read_x and read_y before an idle rising edge, then sample read_pixel
after the edge. Busy or out-of-range reads return zero. At equal depth, later triangles
replace earlier ones.

Run `make test` to test both modules and generate sunset.ppm from simulated
memory. The C++ scene generator only submits triangle commands and reads
pixels back. The frame test checks every address, including clipped pixels,
and a second frame after aborting a clear. Run `make synth` with Yosys for
a generic coarse synthesis and structural check. No device mapping or
timing closure is implied.

## v0.3 • Depth testing

Each triangle carries a single 8-bit depth. Smaller values are closer.
A parallel depth buffer (37.5 KiB) clears to 255. The output stage reads
the previous depth, then commits color and depth together on a less-than
or equal comparison. One final drain cycle prevents back-to-back draws
from observing stale depth. This supports layered scenes, but cannot
resolve two intersecting surfaces within a triangle. The tests cover
overlap in reverse order, equal depths, clear, and single-pixel hazards.

## v0.4 • Shared setup arithmetic

The setup unit evaluates area and three initial edges on successive clocks.
Scanout still visits one candidate per unstalled cycle. The largest absolute
biased edge value is bounded by 2 × 255 × 511 + 1 = 260,611, within the
signed 19-bit range. Geometry and backpressure now use separate random
streams, so setup latency changes cannot silently change test geometry.

Run `make route` with Yosys and nextpnr-ecp5 for a **virtual fit study** on
LFE5U-85F, CABGA381, speed grade 6, at a requested 25 MHz. This is a raw
module with automatically placed pins. The build does not generate a
board-ready bitstream. Reported clock estimates only cover register paths.
A board needs pin assignments, I/O timing, a clock, and a host interface.

| Seed 1 | DSP blocks | Block RAMs | Flip-flops | Combinational cells | Internal clock estimate |
| --- | ---: | ---: | ---: | ---: | ---: |
| v0.3 | 24 | 57 | 512 | 2196 | 65.93 MHz |
| v0.4 | 4 | 57 | 431 | 1857 | 43.37 MHz |

The new version trades some internal clock margin for fewer multipliers.
The longest estimated input-to-register delay also changed from 42.19 ns
to 17.84 ns. Tools used were Yosys 0.72 and nextpnr-ecp5 0.11.1.

Seeds 2 and 3 estimated 41.63 MHz and 44.27 MHz respectively.
The v0.4 stress run passed 100,005 triangles and 499,271,138 accepted
pixels, including randomized output stalls. These are simulated results.

### Cube regression

Run `make frame` to generate cube.ppm. The host rotates eight vertices
and projects them orthographically. The RTL receives twelve triangles
with one depth per face. The test checks 36 orientations, each submitted
in forward and reverse face order, against a CPU reference that tests
the visible quadrilaterals directly. This covers convex cubes only.
