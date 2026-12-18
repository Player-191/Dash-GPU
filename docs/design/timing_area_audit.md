# Dash-GPU v0.8 timing/area audit and clip.sv fix

Scope: audit v0.8 RTL timing/area on ECP5-85K, prototype the top fix in an
isolated copy (/workspace/swarm/timing/repo, upstream commit 8ec4ec1 v0.8),
and produce a unified patch. Nothing outside /workspace/swarm/timing was
modified.

Tool versions actually used:
- Verilator 5.054 2026-11-01 rev vUNKNOWN-built20261210-bbb60a4 (mod)
- Yosys 0.72 (YoWASP, git fef57373c)
- nextpnr-ecp5 0.11.1 (YoWASP)
- GCC 12.2.0 / GNU Make 4.3 (from upstream evidence/v0.8/results.txt)

## 1. Baseline: what was known and what was measured here

Upstream evidence (not re-measured by us except where noted):

| item | result | source |
|---|---|---|
| v0.7 routed Fmax | 35.65 MHz post-route (33.43 MHz placement est.) at 25 MHz target | evidence/v0.7/route.txt |
| v0.7 resources | 6,474 TRELLIS_FF, 10,135 TRELLIS_COMB, 114 IO, 76 DP16KD, 71 MULT18X18D | evidence/v0.7/route.txt |
| v0.7 critical path | fast-path combine color_r -> shade -> blend -> w_color, ~28 ns | evidence/v0.7/route.txt |
| v0.7 bilinear | 12.155 cyc/px (SHADE split cost 1 cycle) | evidence/v0.7/perf.txt |
| v0.8 simulation | make test PASS (Verilator 5.054); ECP5 map/route NOT re-run upstream | evidence/v0.8/results.txt, shader.txt, xform.txt |

Baseline run in this copy: `make test VERILATOR=verilator-cli` was started on
the pristine copy and passed core, frame, test480 and host-test before the
run was stopped (log: test_baseline.log). It was stopped because we edited
clip.sv for the fix while shader/xform builds were still in flight; it is NOT
a complete baseline run. The upstream evidence/v0.8/results.txt records the
full PASS for the same commit and Verilator version.

Baseline v0.8 ECP5 map attempt: `make host-map YOSYS=yowasp-yosys` was run on
the pristine v0.8 RTL. After ~13 minutes Yosys was still inside flatten/opt
on the combinational clipper functions (the log had grown to 22 MB, with
share/opt activation-pattern dumps naming clip_sv_fn/proj_sv); the job was
stopped. No baseline v0.8 route or resource numbers were obtained. The root
cause is visible from the RTL and from a clip-only elaboration:

| clip.sv (original) | count |
|---|---|
| cells after proc/opt | 813 |
| $div | 56 |
| $mul | 101 |
| wire bits | 182,013 |
| port bits | 5,145 |

56 of the 56 dividers and most multipliers come from combinational functions:
`proj_sv` (2 divisions per vertex x 6 vertices = 12, called for both near-clip
output triangles), `hv_cross` (1 division, called at up to 6 call sites in
`clip_hv_fn`), and `sv_cross` (7 divisions: x, y and 5 attributes, called at
up to 6 call sites in `clip_sv_fn` = 42 dividers). Each `/` is a 64-bit
variable division; Yosys techmaps it to a combinational restoring array
(roughly 64 subtract/compare/mux stages of up to 64 bits), so each is
thousands of LUT/CCU2C and tens of ns deep. In addition, clip declares
12x3x128-bit output registers (`o_tri`, 4,608 bits) plus two 12x384-bit
working lists (`lcur`, `lnext`, 9,216 bits): ~15.5 kFF in the original clip
alone (more than double the whole v0.7 design's 6,474 FF), with a 12:1 x
384-bit read mux (`lcur[idx]`) and 12-way 384-bit write decode (`lnext[ln]`).

## 2. Path analysis of v0.8 RTL

### 2.1 clip.sv (original, combinational)
- Near plane: `clip_hv_fn` combinational -> up to two `hv_cross` active per
  triangle. Each `hv_cross` has a 64/64 signed division `tq = dA*65536/den`,
  then 8 multiplies (tq*BW, 2 coordinate deltas, 5 attributes) and shifts.
  The 64-bit divide dominates.
- Projection: `proj_sv` per vertex: 32x15 constant multiply (fine) followed by
  64/32 unsigned division for x and y; 6 vertices instantiated combinationally
  (3 for near-clip triangle 0, 3 for triangle 1) = 12 dividers.
- Screen-space clip: `clip_sv_fn` called on `lcur[idx]` (12:1 mux of 384 bits),
  `d[i]` -> 64-bit subtract -> 7 parallel 64-bit divides/multiplies per
  crossing, up to 2 crossings, then point ordering muxes and 384-bit output.
  Worst combinational chain: lcur mux -> d compare -> cross multiply -> 64-bit
  divide -> add -> mux -> lnext flop; the 64-bit dividers alone make this
  infeasible at 25 MHz and probably exceed the LUT budget of the LFE5U-85F
  (83,640 LUT4/FF) before routing.
- Also 101 $mul in clip alone: a 64-bit-context multiply maps to multiple
  MULT18X18D; many are 18x24/32x18-class, pushing the design over the 156
  DSP budget on its own (v0.7 already used 71).

### 2.2 xform.sv
- Fixed path: 4 x 18x18 signed multipliers + 38-bit add per clock, one matrix
  row per clock (4 clocks per vertex). 4 MULT18X18D (probably 1 DSP each).
  Combinational multiplier+adder path, likely ~12-18 ns; not the v0.7 critical
  path but a candidate once fast-path is split.
- Perspective divide: sequential shift/subtract, 24-bit x and y in parallel,
  50-bit remainder/trial (wreg << bitc barrel shifter + compare/subtract).
  24 clocks per vertex; no combinational divider. Good.
- Vertex-shader path: instantiates the second shader_core (see 2.3). xform
  writes 3x4x32-bit clip registers (384 FF) + 3x8-bit light.

### 2.3 shader_core.sv (2 instances: vertex in xform, fragment in gpu)
- 64x24 program memory (async read at pc) and 32x24 register file with three
  async read ports (A=regs[ra], B=regs[rb], C=regs[rc]) and multiple write
  semantics (pwe, uwe, start loads in0..in3, rd). Pre-techmap: 2 memories,
  2,304 memory bits, 1 $mul per core.
- 24x24 signed multiplier `prod = A*B` maps to 4 MULT18X18D per core (8 DSPs
  total). The whole execute path is one cycle: prog[pc] async read -> decode ->
  regs[ra]/rb/rc 32:1 muxes -> 24x24 multiply -> >>12 -> add C -> write decode
  back to regs[rd]. This is a plausible 10-18 ns path (4-DSP multiply plus LUT
  add/mux) and a new v0.8 timing risk. Pipelining the multiply (or at least
  registering A/B or product with a busy stall) should be the next timing fix.
- Register file has no reset: 768 bits per core as FF/regs because of multiple
  async read ports; program memory 1,536 bits per core may map to distributed
  RAM or FFs.

### 2.4 raster.sv (11-bit)
- Edge/distance arithmetic widened to 26-bit signed (e[0..2], row[0..2]) and
  13-bit increments; 3 edge functions update in parallel during scan.
  Area small (pre-techmap 192 cells, 29 $dffe, 2 $mul estimated? raster has no
  multiply in RTL: the 2 $mul in stat are width/parameter artifacts of Yosys
  before techmap; logic is add/sub).
- 11-bit vertices increase `interp16` sum width to 40 bits (SB=40). The
  interpolators are pipelined 17 stages: each stage is 40-bit compare/subtract
  + mux (no cross-stage combinational chain), so the stage delay is a 40-bit
  carry chain (~ few ns) and is unlikely to be the critical path. 40 bits is
  sufficient (max sum = 2*2047*2047*65535 < 2^39); 39 bits would save only
  17 FF x 5 = 85 FF (~0.5%).

### 2.5 gpu.sv fast path and slow path
- Fast path (untextured/nearest, 1 pixel/clock): color_r -> shade(8x8 mul x3
  + add + shift) -> blend(8x4 mul x3) -> pack565 -> w_color. This was the v0.7
  critical path (~28 ns, 35.65 MHz) and is unchanged in v0.8 for fast_mode.
- Slow path (bilinear/FSH): SHADE/SHADE2 split already done in v0.7; the
  v0.8 fragment shader adds FSH state (shader_core) for slow pixels. Fast
  mode explicitly disables FSH, so fragment shader does not lengthen the
  1-pixel/clock path, but it adds a second 24x24 multiplier core and ~2.3
  kbit of program/register storage.
- Interpolators: 5 x interp16 = 15 24x16 multipliers (each ~2 MULT18X18D =
  30 DSPs), plus 2 uvdiv (sequential 16 stages, no multipliers), plus gpu local
  ~40 $mul for shade/bilerp/blend (many small 8x8/17-bit multiplies; the exact
  DSP split is in the post-synth stat). 76 DP16KD are the framebuffer and z-buffer
  (one read + one write port each, as required by the AGENTS.md invariant).

## 3. Prototyped fix: clip.sv shared sequential divider and multiplier

Patch: timing_fix.patch (applies to commit 8ec4ec1, replaces clip.sv only).

Design:
- Added `clip_div64`: a 64-bit signed restoring divider, one bit per clock
  (64 cycles), start/done handshake. Magnitudes are divided unsigned and the
  sign is applied at the end, matching SystemVerilog signed '/' truncation
  toward zero exactly; den=0 returns 0 (never reached on valid clip edges).
- One shared signed 33x33 multiplier (`mul_a * mul_b` -> 66-bit `mul_p`), mapped
  by Yosys ECP5 synthesis to 4 MULT18X18D (verified with a standalone test
  module: 4 MULT18X18D + 56 CCU2C). All multiplies (projection mx*Kx, my*Ky,
  tq*BW, coordinate deltas, attribute deltas) are sequenced onto it with
  registered operands and a registered 66-bit product.
- Explicit FSM (33 states) sequences: near-plane clip (up to 2 edge crossings),
  vertex projection (3 or 6 vertices, 2 divides each), then 4 screen-space
  planes over up to 12 triangles (up to 2 crossings x 7 divides each).
- Arithmetic widths and rounding were preserved deliberately:
  - proj numerator is nx + (W>>1) as 64-bit unsigned; W is positive after near
    clip, so signed division gives the identical quotient; s8x/s8y use the
    same >>>8 rounding and 24-bit truncation.
  - hv_cross: tq=(dA<<16)/den signed; lb=(tq*BW)/256 is implemented as
    (mp + (mp<0 ? 255 : 0)) >>> 8 to reproduce truncation toward zero; X/Y use
    AX + ((delta*tq)>>>16) low 32 bits; attributes use low 32 bits of lb (only
    product bits [31:16] can affect val[15:0], verified algebraically) and
    val = attrA + product[31:16] mod 2^16.
  - sv_cross: 7 exact signed divisions (x, y, 5 attrs) with low 24/16-bit
    assembly and plane overrides in the same order as the original.
- `o_tri` is aliased to `lcur` (continuous assign); the original copied lcur
  to a separate 4,608-bit o_tri register at S_EMIT. lcur is stable while IDLE
  and gpu only reads o_tri after done before the next clip start, so outputs
  are identical. This removes 4,608 FF.
- The triangle list / plane loop ordering, stale lnext entries, output count
  (ntri) semantics, and all 12 output triangle slots are bit-identical to the
  original (verified below).

Before/after clip elaboration (Yosys proc/opt, same script):

| clip module | original | fixed |
|---|---|---|
| $div | 56 | 0 |
| $mul (RTL; constants fold in map) | 101 | 5 (1 variable; W*128/H*128 constants) |
| cells | 813 | 501 + 56 (clip_div64) |
| wire bits | 182,013 | 135,923 |

Verification:
- Differential Verilator testbench instantiating original clip (renamed
  clip_ref) and fixed clip on identical inputs, comparing ntri and all 144
  words (12 triangles x 384 bits) of o_tri after both complete. 2,300 random
  triangles over seeds 1-5 across 8 input distributions (trivial accept,
  near-crossing, all-outside, near-degenerate, huge coordinates, forced
  one-in near crossings): 0 mismatches. Log: logs/diff_test.log.
- Repository tests with fixed clip (Verilator 5.054): make clip-test PASS with
  exactly the upstream mismatch/boundary counts (viewport 39/786, near clip
  82/710), log: clip_test_fixed.log. Full make test result: see section 5.

## 4. Fresh ECP5 map/route numbers (fixed design)

Command: `make host-map YOSYS=yowasp-yosys` in the fixed copy (Yosys 0.72
YoWASP). Exit 0; host.json 93.5 MB; wall 28m41s (user 8m09s) on the shared
2-core sandbox with other swarm jobs (ABC9 was the long pole on 405,390 AND
gates). Yosys did not emit the trailing stat text in the captured log, so
the cell counts below are computed directly from host.json (applying the same
script to the upstream v0.7 host.json for an apples-to-apples comparison):

| cell type | v0.7 (upstream host.json) | v0.8 fixed (this run) |
|---|---|---|
| TRELLIS_FF | 6,474 | 23,531 |
| LUT4 | 5,485 | 54,357 |
| PFUMX | 403 | 6,527 |
| L6MUX21 | 29 | 1,514 |
| CCU2C | 1,903 | 3,000 |
| MULT18X18D | 71 | 87 |
| DP16KD | 76 | 78 |

Intermediate pre-ABC point from the synthesis log (7.46.14):
23,659 TRELLIS_FF, 78 DP16KD, 87 MULT18X18D, 3,097 CCU2C, and 204,347 generic
cells mapped to 405,390 AND gates plus 1,361,640 AIG nodes (mux-heavy).

Fit context for LFE5U-85F (83,640 LUT4/FF, 208 DP16KD, 156 MULT18X18D,
365 IO): LUT4 54,357 (65%), FF 23,531 (28%), DP16KD 78 (37.5%), MULT18X18D 87
(55.8%). IO is 114 bits from the dash_host wrapper. The design is large but
within the LUT/FF/DSP/BRAM budgets on paper; routing/placement results are
reported below.

Important interpretation: the +48.9 k LUT4 growth vs v0.7 is NOT from the
divider/multiplier fix (which reduced clip to 5 pre-techmap multiplies and 0
dividers). It comes from the v0.8 clip's 12x384-bit lcur/lnext buffers with
variable-index 384-bit writes/reads (and the 12-way gpu clip_otri read), plus
shader_core register-file read/write muxes. The 405k AND gates are dominated
by these wide mux trees. In the original clip these muxes were present too,
plus 56 dividers and 101 multipliers, so the fixed design is far smaller than
baseline v0.8, but it is still ~10x the v0.7 LUT4 count. Reducing the clip
buffers (fix list item 4) is now the top area priority.

nextpnr-ecp5 0.11.1 (YoWASP) directly on host.json:
`yowasp-nextpnr-ecp5 --85k --package CABGA381 --speed 6 --json host.json --freq 25 --seed 1 --lpf-allow-unconstrained`
- Utilisation (packed): TRELLIS_COMB 61,499/83,640 (73%), TRELLIS_FF
  23,531/83,640 (28%), DP16KD 78/208 (37%), MULT18X18D 87/156 (55%),
  TRELLIS_IO 114/365 (31%). Before packing, total LUT4 60,357/83,640 (72%)
  [logic 54,357 + carry 6,000].
- Placement timing: max frequency 19.25 MHz (FAIL at 25.00 MHz target);
  max async->posedge delay 54.56 ns; worst slack -11.95 ns at 40 ns period.
- Routing (262,434 arcs) was stopped after ~8.3 min at 85k arcs (~180 arcs/s;
  placement alone took 926 s: 320 s HeAP + 606 s SA refinement) to stay
  within session time. No routed Fmax or routed critical-path report was
  captured; see section 7.

## 5. Verification evidence (fixed design)

Fixed design verification in this session (Verilator 5.054, Yosys 0.72,
nextpnr-ecp5 0.11.1):
- make test VERILATOR=verilator-cli: PASS, TEST_EXIT=0, 17 PASS lines
  (core, frame, test480, host-test, xform-test, shader-test, clip-test,
  test720). Log: logs/test_fixed.log.
- clip-test: PASS with upstream-identical mismatch counts; log:
  logs/clip_test_fixed.log.
- Differential vs original clip.sv: 2,800+ random case runs over seeds 1-5,
  0 mismatches on ntri and all 12x384 output bits; logs/diff_test.log.
- Patch applies cleanly to pristine commit 8ec4ec1 (git apply --check).
- Yosys pre-techmap: clip.sv 813 cells / 56 $div / 101 $mul -> 501+56 cells /
  0 $div / 5 $mul (one variable 33x33 multiplier; constants fold).
- ECP5 map: exit 0, 23,531 FF, 54,357 LUT4, 6,527 PFUMX, 1,514 L6MUX21,
  3,000 CCU2C, 87 MULT18X18D, 78 DP16KD (section 4).
- ECP5 route: placement estimate 19.25 MHz (FAIL at 25 MHz), packed
  utilisation TRELLIS_COMB 61,499/83,640 (73%), FF 23,531 (28%), DP16KD 78
  (37%), MULT18X18D 87 (55%); routing (262,434 arcs) stopped at 85k arcs
  after ~8.3 min, so no routed Fmax/critical path is reported.

## 6. Prioritized fix list (remaining work toward v1.0)

Expected impacts are engineering estimates from the path/area analysis; only
the clip fix was implemented and measured here.

1. [DONE, tested] clip.sv: replace 56 combinational dividers + 101 wide
   multipliers with one sequential divider + one 33x33 multiplier.
   Impact: makes v0.8 synthesizable/timetable; removes the dominant area and
   combinational depth; cuts clip FF by ~4.6k (o_tri alias) and clip DSP count
   from potentially >150 to 4. Cost: latency per clipped triangle grows from
   a few cycles to roughly: trivial accept ~400 cycles projection + ~40
   screen-clip; each crossing ~67 cycles per division x 7 + ~83 cycles near
   cross. Worst-case full-screen clipped triangle (16 crossings) ~7.5k cycles;
   reasonable for clip-test and most scenes, but worth reducing (see 4).
2. [NEXT, high impact] Split the GPU fast-path combine into two register
   stages: shade outputs -> reg -> blend/pack -> w_color, and align the fast
   metadata slot pipeline accordingly (one extra slot in fs_*). The v0.7
   post-route critical path was this combine at ~28 ns; splitting should cut
   it roughly in half, moving the clock toward the xform/shader/resource
   limit (estimate 50+ MHz at +~100 FF, one extra fast-path latency cycle).
   Must keep bit-identical output; verify with make test + test480 + test720.
3. [NEXT, high impact] Pipeline shader_core execute: register the 24x24
   product (and optionally operands) so multiply no longer sits in the same
   cycle as prog/regfile read, shift/add and write-back. 2 instances; only
   MUL/MAD need an extra cycle (stall pc or add a wait state). Estimate removes
   a ~10-18 ns path for +~100-150 FF per core; shader programs are short so
   throughput impact is small. Consider sharing one 24x24 multiplier between
   vertex and fragment cores (their lifetimes do not overlap under the current
   single-command flow) to save 4 MULT18X18D if DSPs become tight.
4. [MEDIUM, area] Replace clip's triangle-list buffer with a sequential
   Sutherland-Hodgman polygon clip (single 8-vertex x 128-bit working polygon,
   fan-triangulated at the end). 5 planes (near + 4 viewport) bound vertices
   at 3+5=8 and triangles at 6, eliminating the lcur/lnext arrays
   (9,216 FF) and the 12:1 x 384-bit mux; estimated saving ~7-8 kFF (~30% of
   the v0.8 FF total) and a large mux/LUT reduction. It also fixes the latent
   12-triangle overflow in the current per-triangle plane loop (separate
   triangulation can double each plane to up to 32 candidates; original and
   fixed clip both index lnext[ln] with 4-bit ln without a guard).
   A cheaper immediate step is capping storage at 6 entries if degenerate
   triangle splitting is dropped, saving 4,608 FF, but exact behaviour changes
   on multi-plane clipped triangles.
5. [MEDIUM, DSP] Reduce interp16 from 3 to 2 multipliers via
   wa*a+wb*b+wc*c = wa*(a-c)+wb*(b-c)+area2*c (requires wa+wb+wc == area2
   for valid covered pixels; verify against raster weights before using).
   Saves 5 x 24x16 multipliers (~10 MULT18X18D). Also shrink SB 40 -> 39 bits
   (sum < 2^39 mathematically) saving 17 FF per interp + narrower carry
   chains (small, ~0.5% area, safe).
6. [LOW, DSP/area] xform fixed transform uses 4 18x18 multipliers in one
   cycle; one shared 18x18 multiplier over 4 cycles per matrix row would save
   3 MULT18X18D and shorten that path (4 -> 16 clocks per vertex; vertex
   transform is per-triangle, cost negligible vs raster).
7. [LOW, area] gpu local logic has ~40 small multipliers (shade/blend/bilerp
   functions called per channel/state). In the slow path, time-share a single
   8x8/17-bit multiplier across channels (already multi-cycle); fast path
   needs its 3 shade multipliers in parallel to keep 1 px/clock, unless a
   different throughput trade is acceptable. Audit exact DSP count after the
   next map run before spending effort here.
8. [NOTE] BRAM usage (76 DP16KD) is the two 240x160 16-bit buffers; this is
   unchanged by the clip fix and matches the AGENTS.md single-read/single-write
   port rule. For 640x480/1280x720 builds the buffers are parameterised and
   will scale; keep the port invariant.

## 7. Caveats / honest limitations
- We did not complete a baseline v0.8 ECP5 map/route: the combinational
  clipper made Yosys opt/share run >13 minutes without finishing, and we
  stopped it to free the 2-core sandbox. Baseline v0.7 numbers are upstream
  evidence, not re-measured here.
- Fresh generic ECP5 numbers for the fixed design are simulation/estimated
  fit only (Yosys/nextpnr), with unconstrained pins and no physical
  measurement. See section 4 for exact commands and outcomes.
- Routed Fmax was not obtained: nextpnr placement estimated 19.25 MHz (FAIL
  at 25 MHz) and routing was stopped at 85k/262,434 arcs to stay within
  session time. The placement timing is dominated by the 73% TRELLIS_COMB
  utilisation and wide mux routing; it is not a routed signoff number.
- The local make test baseline was interrupted (partial PASS before edit);
  upstream evidence/v0.8/results.txt is the reference for the baseline full
  PASS. The fixed design's full test result is in section 5.
- The clip FSM adds multi-cycle latency to every clipped draw; trivial accept
  is faster than crossing paths, but per-triangle clip latency is not
  benchmarked against the old combinational latency (the old one was not
  practical to run).
