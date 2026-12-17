# Dash-GPU v0.1

First prototype of a flat-color triangle rasterizer in SystemVerilog.
Run `make test` with Verilator 5, GNU Make and a C++ compiler.
Tested with the Verilator 5.38.0 Python distribution. For that distribution use
`make test VERILATOR=verilator-cli`.

## Interface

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
The module needs a framebuffer and display interface to produce video.
It does not yet implement depth testing, shading or texture sampling.

Dash-GPU is developed in public at https://github.com/Player-191/Dash-GPU.
