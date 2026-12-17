# Dash-GPU version history

## v0.5 simulation · [Lighting and depth pipeline](https://github.com/Player-191/Dash-GPU/commit/10cb9d83858496f11c5c5ab0f68229bb11206e62)

- [Six animated demos](https://github.com/Player-191/Dash-GPU/commit/067a09feeadd9a6d0b997c84c53fa532591fbf4e) rendered 480 frames. All three virtual routes met the 25 MHz internal target. [Evidence](evidence/v0.5/demo.txt)
- Added a [Rust crossing test](rust/driver.rs) with a C++ bridge. Both drivers matched across 153,600 pixels. Forced relinking after Rust builds to avoid stale binaries. [Results](evidence/v0.5/rust.txt). No speed benchmark or hardware change.
- Added interpolated intensity and depth. The CPU supplies vertex lighting. See [simulated planet](evidence/v0.5/lighting.png).
- All 72 cube frames and 153,600 crossing samples passed. Cube and sunset hashes stayed unchanged. [Test evidence](evidence/v0.5/results.txt)
- ECP5 mapping uses 13 multipliers and 57 block RAMs versus 4 and 57 previously. Extra pipeline stages increase draw latency. The saved netlist passed a separate structural check after the map log stopped at ABC.
- No functional test failures observed. Physical board tests, I/O timing and on-chip lighting calculations remain open.

The links point to the code at each milestone on GitHub. All image checks so far ran in simulation.

## [v0.4](https://github.com/Player-191/Dash-GPU/commit/4882d5d6a2c35ed01039df78d4369484a492c112) · Smaller triangle setup circuit

- **Changed** — Shared multipliers across triangle setup steps and narrowed the arithmetic. Setup adds four cycles per nondegenerate triangle. The projected ECP5 design went from 24 to 4 multiplier blocks. The seed 1 internal clock estimate fell from 65.93 to 43.37 MHz.
- **Checked** — The extended run covered 100,005 triangles and 499,271,138 accepted pixels. Three virtual ECP5 placements met a 25 MHz internal target. See [method and limitations](README.md).
- **Follow-up** — The [cube regression](https://github.com/Player-191/Dash-GPU/commit/1c91d0dc5eabdb4b04009afcf784a272d5a5872e) tested 36 orientations in two face orders. All 72 frames matched a separate CPU coverage calculation. [Image](evidence/v0.4/cube.png) · [Default test output and hashes](evidence/v0.4/results.txt)
- **Still missing** — Host code transforms and projects vertices. No interpolated color or depth, textures, programmable shaders, physical FPGA validation or measured game frame rates.

## [v0.3](https://github.com/Player-191/Dash-GPU/commit/5f62b05bb5c5c75105e052c167b814d617ce735b) · Depth buffer

- **Changed** — Stored an 8-bit depth per pixel. Nearer triangles win. Equal depths let the later draw win.
- **Checked** — Tested reversed overlap, equal depths, clears and consecutive writes to the final pixel.
- **Limit** — One depth value per triangle cannot model surfaces crossing within a face.

## [v0.2](https://github.com/Player-191/Dash-GPU/commit/a48dd99ca127b69484caae363234848604a8fac0) · Framebuffer

- **Changed** — Added a 240 × 160 RGB565 frame, background clears, clipped writes and synchronous readback.
- **Checked** — Read all 65,536 input addresses and verified 38,400 pixels after reset and clear.
- **Limit** — Drawing order determined visibility. No depth buffer or display controller.

## [v0.1](https://github.com/Player-191/Dash-GPU/commit/3c14cac78b28144aa39655a6ade1d26c4f7a0ccf) · Triangle coverage

- **Changed** — Converted integer vertices to flat-color pixels using a top-left edge rule.
- **Checked** — 255 cases passed with 1,208,207 pixel transfers. Later versions separate the random geometry and stall sequences, so totals differ.
- **Limit** — Streamed pixels only. No stored frame or depth test.
