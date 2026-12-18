# Dash-GPU roadmap — gaming first

**Mission.** A small open FPGA GPU that natively runs real games. Not an AI
accelerator and not a graphics-demo toy: the measure of progress is real game
frames rendered by the RTL and replayed from real game command streams.

## v0.9 — Game-ready pipeline (in progress)
Replay real Quake 1 (then Quake 2) command streams through the RTL and match a
reference renderer.
- RTL "pack A": RGBA4444 texels + alpha test, modulate blend (dst*src/255),
  per-draw depth_write / depth_test enable, separate log2u/log2v, 24-bit
  texel addresses, clear mask.
- Driver-side per-triangle UV renormalisation (K = min(w)) for Quake's
  4..4096 depth range; RGBA/palette upload; GL-subset command encoder.
- Capture: GPL engine (QuakeSpasm / Yamagi Q2) + GL interposer -> command
  streams; verify live frame vs stream replay.
- Rust driver/runtime (libGL shim + command encoder).

## v1.0 — Performance parity and lead
- Stall-free 4-lane quad fragment pipeline, 8-texel line cache, 32x32 tile
  rendering with valid bitmap, command FIFO, clock closure to ~100 MHz
  (plan: docs/design/v1_perf_plan.md). Target: beat Pinedra's 200-250 Mpx/s
  bilinear and ~1M tris/s by 1.5-2x on equivalent workloads.

## v1.1 — Playable integration
- Command processor, vertex/index buffers, texture upload, mipmaps, scissor,
  palette LUT, alpha test polish; playable simulation loop and frame-time
  measurements on captured gameplay.

## v1.2 — Quake 1, Quake 2, Quake 3
- Gameplay replay (attract mode / recorded inputs) of Quake 1, Quake 2 and
  Quake 3 through Dash-GPU RTL, correctness tests vs reference renderers, and
  documented frame rates / cycles.

## Current status
v0.8 complete (programmable vertex/fragment shaders, hardware clipping,
1280x720 support). v0.9-dev: pipelined bilinear back end (2.77x), fuzz and
review fixes, imported Spot model demo. **Dash-GPU cannot yet play Quake**:
the game-side features above (pack A, capture, driver) are the next work.
