# Dash-GPU release practice

Keep development public in Player-191/Dash-GPU. Work one milestone at a time.
For every version, update CHANGELOG.md with the changes, tradeoffs, tests
actually run, failures, work deferred and known limitations. Preserve prior
entries and link the relevant commits. Update README.md with current results.

Run make test. Save concise actual output, tool versions, reproduction steps
and frame hashes under evidence/vX.Y/. Include representative images from
simulator readback for visual changes and identify any scaling. Compare
the saved image against the generated frame before publishing. For changes
without visual output, provide relevant logs or measurements instead.

Distinguish simulation, estimated FPGA fit and physical measurements.
Report skipped tests explicitly. Never publish credentials or build caches.
Check the published files and links on GitHub after each upload.

## v0.6 interface notes (keep these invariants)

- Texel port: `tex_req`/`tex_addr` accepted with `tex_ok`, answered in
  order on `tex_rsp`/`tex_data`. The simulation model answers four ticks
  after the request is visible; the fast path aligns its metadata slots to
  that latency. A variable-latency memory needs a response queue first.
- Untextured and nearest draws run the static one-pixel-per-clock path;
  bilinear runs the multi-cycle back end. Both must stay bit-identical to
  the reference arithmetic in `texture.inc`; run `make test`
  (240x160 plus the `-GW=640 -GH=480` build in `test480`) before publishing.
- `pixels` and `zbuf` must keep exactly one synchronous read port and one
  write port, or Yosys stops inferring DP16KD and expands them to flip-flops.
- The top-level port list is I/O-limited for ECP5 placement (386 bits vs
  365 cells). Before routing, add a pin-efficient host interface (register
  port or command FIFO); do not add top-level ports casually.
