# Dash-GPU version history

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