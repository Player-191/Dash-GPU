# Dash-GPU v0.3

First prototype of a flat-color triangle rasterizer in SystemVerilog.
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
Setup uses combinational products. Scan steps use additions.

## Verification

Five directed and 250 seeded random triangles, random stalls, comparison
of every output location with an independent floating-point coverage test,
duplicate detection and RGB checks. Initial run passed with 1,208,207 pixel
transfers. This is simulation only. No FPGA timing, resource or FPS results.
The raster module feeds the framebuffer below.
It does not yet implement depth testing, shading or texture sampling.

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
