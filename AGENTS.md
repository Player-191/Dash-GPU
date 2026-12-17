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
