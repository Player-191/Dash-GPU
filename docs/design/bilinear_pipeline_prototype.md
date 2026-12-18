# Optimization A — pipelined bilinear back end

Isolated copy: `/workspace/swarm/perfproto/repo` (original `/workspace/Dash-GPU` untouched)
Patch: `perf_patch.diff` (touches only `gpu.sv`, +143 / -12)
Benchmark harness: unmodified `bench.cpp`, 240x160 build, Verilator 5.054, fixed 4-tick texel
memory latency, `tex_ok` held high, 4 texel requests per bilinear pixel.

## Result

| bench event (240x160, 24,000 covered px) | before | after |
|---|---:|---:|
| clear | 38,401 | 38,401 |
| untextured 200x120 | 48,087 (2.004 cyc/px) | 48,087 (2.004 cyc/px) |
| nearest textured | 48,087 (2.004 cyc/px) | 48,087 (2.004 cyc/px) |
| **bilinear textured** | **291,726 (12.155 cyc/px)** | **105,374 (4.391 cyc/px)** |
| bilinear second identical rect | 291,726 | 105,374 |
| bilinear depth-failed over nearer quad | 65,831 (2.74 cyc/px) | 65,831 (2.74 cyc/px) |
| untextured alpha blend | 48,087 (2.004 cyc/px) | 48,087 (2.004 cyc/px) |
| 1000 small 4x4 right tris | 60,000 (60.0/tri) | 60,000 (60.0/tri) |
| 1000 small 4x4 nearest tris | 60,000 (60.0/tri) | 60,000 (60.0/tri) |
| 1000 small 4x4 bilinear tris | 77,340 (77.3/tri) | 68,714 (68.7/tri) |

Bilinear cycles/px: **12.155 -> 4.391** (**2.77x** faster), texel requests unchanged at
**96,000 (4.00 per pixel)**. Request port utilisation went from 3.04 cycles/request to
1.10 cycles/request (~91% of the single-request-port limit).

Derived at the 35.65 MHz post-route clock from `evidence/v0.7/route.txt` (note: that
route predates the v0.8 shader/clip cores and was not re-run here):
- bilinear covered pixels: **2.933 Mpx/s -> 8.120 Mpx/s**
- bilinear texel reads: 11.7 Mtex/s -> 32.5 Mtex/s (~91% of 35.65 Mreq/s port peak)
- small 4x4 bilinear triangles: 461k tris/s -> 519k tris/s
- untextured / nearest / depth-failed / clear: unchanged.

Full outputs are in `bench_before.txt` and `bench_after.txt`.

## What changed (`gpu.sv` only)

The slow bilinear path was a serialised FSM per pixel: accept, depth check, 4 request
cycles, wait for 4 responses, filter, shade, blend/write. The new **pipelinable bilinear
back end** applies only when `pipe_mode = !fsh_en_r && tex_en_r && bil_r` (textured
bilinear draws without a fragment shader). Fragment-shader commands keep the original
legacy FSM unchanged, gated by `!pipe_mode`, and the fast untinted/nearest path is
untouched.

Pipeline structure:
1. **Accept / depth check (`pc_*`)**: captures the covered pixel from the front-end
   output and reuses the existing synchronous framebuffer/depth read. Next cycle the
   depth test `pc_pz <= rz` decides pass/fail. Failing pixels are dropped without any
   texel request (same early-rejection behaviour, ~2 cycles/pixel); passing pixels wait
   in a one-entry slot.
2. **Request engine (`rq_*`, `sreq_*`)**: emits 4 texel requests per pixel, one per
   clock, back-to-back across pixels (next pixel is loaded on the edge that emits the
   previous pixel's fourth request). Addresses use the same `u0/u1/v0/v1` selection,
   `wcoord` wrap/clamp and shift arithmetic as before, with registered request outputs.
3. **Context FIFO (`ctx_*`, depth 4)**: carries per-pixel metadata",
   `uf/vf, pz, light, paddr, old_c` from request time to response completion. Steady
   bilinear uses at most 2 entries; if memory latency increases, the FIFO backpressures
   new request loads instead of overflowing.
4. **Response capture**: responses are counted per pixel into the shared `texel[0..3]`
   buffer. On the fourth response the head context moves to the filter stage and is
   popped (push/pop on the same edge is handled).
5. **Filter -> shade -> blend/write**: three pipeline registers (`cf_*` -> `sh_*` ->
   `wr_*`), using the exact existing `bilerp`, `shade`, `blend8`, `re/ge/be` and
   `pack565` functions. Arithmetic, texel ordering (`t0..t3`), fractional weights and
   depth compare are bit-identical to the legacy path.
6. **Control**: `busy`, drain completion, clip multi-triangle sequencing (`C_RUN`) and
   `advance` include `pipe_busy` / `!pc_valid` so the raster front end is paced at the
   request rate and no command can start before the pipeline is empty.

## Test evidence actually run

Command: `make test VERILATOR=verilator-cli` in `/workspace/swarm/perfproto/repo`
(exit status 0). Output:

```
PASS 255 triangles, 1266954 accepted pixels
PASS 65536 read addresses and 38400 post-reset pixels
PASS depth order, ties, pipeline drain, far plane, depth clear
PASS 36 cube orientations x two face orders
PASS 153600 crossing samples including winding, depth ties and light ramp
PASS texture nearest, bilinear, wrap, clamp, alpha and 16-bit depth
PASS parameter resolution clear, clipping and wide untextured draw
PASS texture nearest, bilinear, wrap, clamp, alpha and 16-bit depth
PASS dash_host register bus: clear, triangle, status, readback
PASS xform: 16 random MVP triangles match fixed-point model, max float error 0.50 px
PASS shaders: vertex shader geometry, shader light, fragment pass/tint/invert, textured fragment
PASS clip: trivial accept identical to unclipped transform
PASS clip: viewport rectangle clip matches reference within edge tolerance
PASS clip: homogeneous near-plane clip matches reference within edge tolerance
PASS clip: fully outside triangle produces no pixels
PASS parameter resolution clear, clipping and wide untextured draw
PASS texture nearest, bilinear, wrap, clamp, alpha and 16-bit depth
```

This covers core, frame, test480 (640x480), host, xform, shader, clip and test720
(1280x720). Frame hashes after the change match `evidence/v0.5/results.txt` exactly:

```
e077e05a0f07a59c8eca0c8ce094ae10b6bf7681f58e09ec61cb5f5e0568d1b7  cube.ppm
43b50756c43911bc7c02cb458358f0388ce8f5de892048f44f1e45bc801cc49a  left.ppm
192be13a2a61fb6666130017c2965a8a7c3aa3dbd67fb2e8ea2aa64b7b9f6ad6  right.ppm
98bb671f6f7f13fb8520f304caf4643fda3caaf98a947bf1d7000fc0569e20b9  sunset.ppm
```

Not run: `make map` / `make route` / synthesis (Yosys and nextpnr-ecp5 are not
installed in this sandbox). No physical or timing-closure claims are made.

## Risks / limitations

- **No speedup for fragment-shader draws**: `fsh_en_r` (including bilinear + fragment
  shader) stays on the serialised legacy FSM, so shader tests stay bit-exact but are not
  accelerated. That path can be pipelined separately once the shader core is pipelined.
- **Interface assumptions**: in-order texel responses (AGENTS invariant) and `tex_ok`
  held high during pipe requests (the test models do this; the existing fast path also
  ignores `tex_ok`). A variable-length or backpressured memory needs `sreq` hold/retry
  logic; the context FIFO does absorb extra in-flight latency up to its depth.
- **Area / Fmax not measured**: roughly ~630 FFs added (4x71-bit context FIFO ~284 FFs
  plus accept/filter/shade/write pipeline ~349 FFs), with filter/shade/blend still split
  across separate stages. ECP5 map/route should be re-run before release; the 35.65 MHz
  figure used above is the older v0.7 route with different cores.
- **Small triangles**: bilinear 4x4 triangles improved 77.3 -> 68.7 cycles/tri; the
  60-cycle fast-path/command-drain small-triangle cost was not touched (that is
  optimization C, separate work).
- **Bit-exactness**: verified by all tests and four frame hashes above; bilinear
  depth-failed performance is unchanged (2.74 cyc/px).

## Reproduction

```sh
cp -r /workspace/Dash-GPU /workspace/swarm/perfproto/repo
cd /workspace/swarm/perfproto/repo
git apply ../perf_patch.diff
verilator-cli --cc --exe --build -j 4 --Mdir obj_bench --top-module gpu \
  gpu.sv raster.sv xform.sv shader_core.sv clip.sv bench.cpp
./obj_bench/Vgpu
make test VERILATOR=verilator-cli
```
