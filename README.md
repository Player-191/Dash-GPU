# Dash-GPU v0.5 simulation

![Six simulated scenes](evidence/v0.5/scenes.png)

Native 240 × 160 frames in playback order. The host generates geometry,
motion and vertex lighting. The RTL rasterizes each scene and writes the
framebuffer. The six demos cover a ringed planet, rotating cube, crossing
planes, wave mesh, sunset sail and spinning torus.

Run `make demo VERILATOR=verilator-cli` to render 480 PPM files and
`python3 reel.py` to create Dash-GPU-v0.5.mp4 on Linux with FFmpeg,
libx264, drawtext and DejaVu fonts. The video adds labels outside a 4×
nearest-neighbor viewport. Playback at 20 fps is an editing choice.

All three virtual ECP5 layouts passed the 25 MHz internal target.
Final estimates were 42.10, 38.97 and 42.72 MHz. The design uses 13 DSP
blocks, 57 block RAMs, 1,100 flip-flops and 2,992 combinational cells
(seed 1). Pin locations and external timing remain unconstrained.
[Reproduction and results](evidence/v0.5/demo.txt)

## Shading and depth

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

Run `make test VERILATOR=verilator-cli` with the Verilator Python wheel.
The two new files are left.ppm and right.ppm. Earlier measurements below
apply to their named versions.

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

## v0.4 baseline

A SystemVerilog triangle rasterizer with a 240 × 160 color buffer and an 8-bit depth buffer.

[Version history and limitations](CHANGELOG.md) · [Test results and hashes](evidence/v0.4/results.txt) · [Cube test](cube_test.inc)

![Simulated cube with an orange top and blue and purple sides](evidence/v0.4/cube.png)

**Simulated framebuffer, enlarged 3×.** The host projected eight vertices.
Dash-GPU filled twelve triangles and tested depth. All 72 frames matched
the reference across 36 orientations and two face orders. This preview
shows the first orientation. No physical FPGA was used.

## Reproduce the image

Run `make test` to generate `cube.ppm` and `sunset.ppm`. Compare their
SHA-256 hashes with the test results above. With ImageMagick 6, run
`convert cube.ppm -scale 300% preview.png` to reproduce the enlarged view.

Run `make test` with Verilator 5, GNU Make and a C++ compiler.
Tested with the Verilator 5.38.0 Python distribution. For that distribution use
`make test VERILATOR=verilator-cli`.

## Raster interface

Pulse synchronous active-high reset first. Pulse start for one rising edge
while busy is low. Supply three unsigned integer vertices (0 through 255)
and 24-bit RGB. Coordinates increase rightward and downward.
The output is a stream of (x,y,rgb) pixels accepted on rising edges with
valid and ready high. Hold ready low to pause a valid pixel. Done pulses
after completion, including for zero-area inputs which produce no pixels.

Both vertex orders work. The engine checks one candidate per unstalled
clock in the bounding box at pixel centers, using top-left edge ownership.
Maximum pixel index is 254 because vertices are integer boundaries.
Setup takes four cycles for nondegenerate triangles. Scan steps use additions.

## Verification

Five directed and 250 seeded random triangles, random stalls, comparison
of every output location with an independent floating-point coverage test,
duplicate detection and RGB checks. The default v0.4 run passes with 1,266,954 pixel
transfers. Run `make stress` for 100,000 random triangles plus directed tests.
The raster module feeds the framebuffer below.
The v0.4 core uses flat color.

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
