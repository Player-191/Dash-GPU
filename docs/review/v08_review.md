# Dash-GPU v0.8 adversarial review

Scope: read-only review of commit `8ec4ec1` (v0.8 clip merge) copied to
`/workspace/swarm/review/repo`. No project files were modified. Reproduction
sources and captured output are in `docs/repro/` (`results.txt`).

Tools: Verilator 5.054 (`verilator-cli`), g++ 12.2.0. Baseline
`make test VERILATOR=verilator-cli` result is recorded at the end of this file.

## Findings summary

| ID | Severity | Status | Area | Finding |
|----|----------|--------|------|---------|
| F1 | High | Confirmed | gpu.sv fragment shader | Fragment shader is re-started on its own `done`; every fragment after the first gets the previous fragment's output. |
| F2 | High | Confirmed | clip.sv projection | 24-bit truncation of projected coordinates wraps at 1280x720, drawing off-screen geometry inside the viewport. |
| F3 | High | Confirmed | clip.sv near-plane attributes | Extrapolated near-plane intersection attributes wrap modulo 2^16 when a vertex is behind the camera. |
| F4 | Medium | Confirmed | shader_core.sv uniforms | Uniform indices u20..u31 alias registers R0..R11; the host accepts 5-bit indices 20..31. |
| F5 | Medium | Confirmed | shader_core.sv writes | Program and uniform writes are accepted while busy and alter in-flight execution. |
| F6 | Low | Confirmed | shader_core.sv PC wrap | HALT at pc 63 works, but fall-through at pc 63 wraps to 0 and runs forever if the program contains no HALT. |
| F7 | Low | Confirmed | host.sv | `dash_host` cannot enable the hardware clipper (`clip_en` tied 0, no CTRL bit); `host_test` has no v0.8 register coverage. |
| F8 | Low | Confirmed | Docs / evidence | Several evidence/README/comment claims do not match code or test coverage (see F8). |
| F9 | Low | Suspected | host.sv | `rd` input is unused; `rdata` is driven even when `rd=0` (may violate a bus contract). |

Confirmed: 8 findings (3 High, 2 Medium, 3 Low). Suspected: 1 Low.

---

## F1 (High, confirmed) Fragment shader outputs are stale by one fragment

**Where:** `gpu.sv:264` (`.start(state==FSH)`) and `gpu.sv:398` (`FSH: if(f_done)`); `shader_core.sv:46` (`start && !busy`).

**Mechanism:** `state==FSH` is a level, not a one-cycle start pulse. At the
clock where the GPU sees `f_done` and captures `f_o0..f_o2`, it is still in
`FSH`, so the shader core simultaneously sees `start=1`, `busy=0` and
re-launches the program with the *previous* pixel's `f_in0..f_in3`. The next
pixel's result is therefore computed from stale inputs. `f_busy` is also not
part of `gpu.sv:282` `busy`, so the core can still be executing after
`done`.

**Repro:** `docs/repro/gpu_adv.cpp` (linked against repo `obj_sh/Vgpu__ALL.a`).
One untextured triangle with a smooth light ramp is drawn twice: once through
the fixed-function path (white colour) and once with fragment program
`mov r8,r0; mov r9,r0; mov r10,r0; halt` (passes R0=light as grey). The fixed
function shade of white is exactly the light value, so the frames must match.

```
FSH light vs fixed: mismatches=3752 / 38400
  (24,20): fixed=0020 fsh=0000
  (27,20): fixed=0841 fsh=0020
  (30,20): fixed=0861 fsh=0841
  (33,20): fixed=1082 fsh=0861
```
At (27,20) the FSH result is the fixed result from the previous covered pixel
(24,20), confirming a one-pixel/one-fragment lag rather than an arithmetic
difference.

**Impact:** The existing `shader_test` fragment cases use a constant colour
and constant texture coordinates, so the stale pixel has the same value and
the tests pass. Demo scene 10 uses textured bilinear fragment programs with
varying UV, so its recorded frames are affected by the same bug. Any fragment
program with at least one instruction before HALT is affected.

**Suggested fix:** Drive `.start` with a single-cycle pulse when entering
`FSH` (register a `fsh_start` pulse from the `CHECK`/`TEX` transition and
clear it after one clock), or gate the start with
`.start((state==FSH) && !f_busy && !f_done)`; also include `f_busy` in the
GPU busy/drain conditions so a new command cannot start while the fragment
core is still running.

---

## F2 (High, confirmed) Clipper projects through 24-bit truncation; wraps at 1280x720

**Where:** `clip.sv:37-38`:
`sx = 24'((s8x + 64'sd128) >>> 8);` / `sy = 24'((s8y + 64'sd128) >>> 8);`.

**Mechanism:** `s8x/s8y` are 64-bit signed and correctly computed, but the
result is truncated to signed 24 bits before viewport clipping. For
W=1280, H=720, with W=256 (all vertices on/inside the near plane), the true
screen x is `640 + 2.5*X`. For X around 6.71M, the true x is around
16,777,xxx (far outside the 1280-pixel viewport), but the low 24 bits wrap to
0..1279, so the viewport clipper treats the vertices as inside.

**Repro A (fresh clip-only build, W=1280,H=720):**
`verilator-cli ... --Mdir obj_clip1280 -GW=1280 -GH=720 --top-module clip clip.sv clip_adv.cpp`
then
`./obj_clip1280/Vclip 6710710 -200 256 6710910 0 256 6711100 200 256 1`

```
cycles=12 done=1 busy=0 ntri=1
tri 0: (199,641) (699,360) (1174,79)
```
The true projected x values are 16,777,415 / 16,777,915 / 16,778,390 (all
outside the 1280-wide viewport); the RTL outputs an inside triangle.

**Repro B (full GPU at 1280x720):** `docs/repro/gpu720_wrap.cpp`, linked
against `obj720/Vgpu__ALL.a`. Fixed transform matrix uses
`m00=m02=131071, m11=4096, m33=256`; vertices `(vx,vy,vz)` are
`(100000,-200,109711)`, `(100000,0,109718)`, `(100000,200,109723)`, which
produce clip X=6,710,700/6,710,924/6,711,084 and W=256.

```
draw pixels=22480 bbox=(178,80)-(1131,638)
(expected 0: true screen x ~16,777,xxx outside 1280 viewport)
```
The same mechanism is reachable at 640x480 (X range produces true x up to
about 15.9M, beyond signed 24-bit; wrapped values land at negative x), and
all resolutions below 240x160 happen to fit because the maximum fixed-path X
is about 12.71M and the projection scale is smaller.

**Suggested fix:** Keep projected coordinates in a wider signed type
(e.g., signed 32/40-bit) through the viewport-rectangle clipper, or clip against
a homogeneous/guard-band region before truncation; only narrow/clamp after
all four viewport planes have been applied. Add `clip_test` runs at
640x480 and 1280x720.

---

## F3 (High, confirmed) Near-plane attribute extrapolation wraps modulo 2^16

**Where:** `clip.sv:93-94` in `hv_cross` (`val[15:0]` stored into the
16-bit attribute fields); the same 16-bit fields are used by
`clip.sv:160-...` and loaded by `gpu.sv:317,327` (`la<=ltri[112+:8]`, `za<=ltri[96+:16]`).

**Mechanism:** Screen-linear attributes require screen-space extrapolation
when a triangle edge crosses the near plane with a negative-w (behind camera)
vertex. `hv_cross` computes the correct rational parameter
`lb = t * wB / WMIN` (validated algebraically and against the depth/vw/uw
values below), but the result can be far outside 0..65535 and is truncated to
16 bits without saturation. This is not a formula error; it is an overflow
of the attribute storage width. The GPU then uses the low 8 bits for light
and iw, and the 16-bit wrapped value for depth/vw/uw.

**Repro:** `docs/repro/clip_adv.cpp` (fresh Verilator build of `clip.sv`):
`./obj_clip_adv/Vclip 0 0 4096 -273 137 -4096 200 80 4096 0 0 255 255 0 255 65535 255 65535 65535 0 0 255 0 0`
(args: x y w per vertex, then light depth iw vw uw per vertex). Vertex A
(w=4096) attrs light=0 depth=0 iw=255 vw=255 uw=0; vertex B (w=-4096)
light=255 depth=65535 iw=255 vw=65535 uw=65535; vertex C (w=4096)
light=0 depth=0 iw=255 vw=0 uw=0. With wA=wC=4096, wB=-4096, the near-plane
screen parameter is -7.5.

```
tri 0:
  v0 xy=(120,80) attr light=0 depth=0 iw=255 vw=255 uw=0
  v1 xy=(60,60) attr light=63623 depth=32775 iw=255 vw=34943 uw=32775
  v2 xy=(110,47) attr light=63623 depth=32775 iw=255 vw=32775 uw=32775
```
Expected exact extrapolations are light `-1912.5`, depth `-491512.5`,
vw `-489345`, uw `-491512.5`; the RTL values are exactly those values
reduced modulo 65536 (e.g. light `-1913 mod 65536 = 63623`). The clipped
vertices (60,60) and (110,47) are inside the viewport. GPU light extraction
takes the low byte: `63623 & 0xFF = 135`, not the extrapolated value and
not a saturation to 0/255; depth becomes 32775 instead of a saturated/wide
negative value.

**Impact:** Any near-plane-clipped triangle with a behind-camera vertex and
varying light/depth/UV/IW attributes can get wrapped darkness/lighting,
depth-test errors, and broken texture coordinates. `clip_test.cpp` only
compares coverage/colour for flat light/depth and never inspects attributes,
so it passes.

**Suggested fix:** Carry attributes through near-plane and viewport clipping
in wider signed fields (e.g. signed 24/32-bit) and saturate at the final
conversion to 0..65535 (light to 0..255, or whatever contract is chosen),
rather than keeping only `val[15:0]` at each crossing. Add a reference test
that inspects the five attribute fields for a behind-camera crossing.

---

## F4 (Medium, confirmed) Uniform indices u20..u31 alias R0..R11

**Where:** `shader_core.sv:40`:
`wire [4:0] uridx=(uaddr<5'd4)?(5'd4+uaddr):(5'd12+uaddr);`
and `shader_core.sv:44`: `if(uwe) regs[uridx]<=24'(udata);`.
Host exposes a 5-bit index at `host.sv:114` without validating it.

For valid u0..u19 the mapping matches the docs and assembler
(u0..u3 -> R4..R7, u4..u19 -> R16..R31). For u20..u31 the 5-bit sum
`12+uaddr` wraps: u20->R0, ..., u31->R11, so a host write to an
out-of-range uniform corrupts inputs (R0..R3), the low uniform bank
(R4..R7), or shader results (R8..R11).

**Repro:** `docs/repro/shader_adv.cpp` (fresh `shader_core.sv` build):
```
after u28..u31: o0=123456 o1=234567 o2=345678 o3=0abcde o4=000000
u20 (out of range) during busy -> o0=222222 (in0 was 111111)
```
The first line writes u28..u31 and directly observes them in o0..o3 =
R8..R11. The second writes u20 during execution and changes R0 (the shader
input), which is then copied to o0.

**Suggested fix:** Guard the uniform write with `uaddr < 5'd20` (ignore or
flag out-of-range writes) and validate/limit `shidx` in `host.sv`.
Document/handle the 5-bit address space explicitly.

---

## F5 (Medium, confirmed) Program and uniform RAM writes are accepted while busy

**Where:** `shader_core.sv:43-44` (`if(pwe)`/`if(uwe)` are outside the
`reset`/`busy` state machine and are unconditional). `host.sv:37-41`
exposes `sh_pwe`/`sh_uwe` with no busy gating.

**Repro:** `docs/repro/shader_adv.cpp`:
- A 10-NOP+HALT program is started; at cycle 2 pc=4 is rewritten to HALT.
  The program now finishes in ~6 cycles instead of the unmodified ~10.
- Program `nop; mul r8,r0,r16; halt` (r16 = u4 = 1.0) is started with
  in0=4096; while busy, u4 is rewritten from 4096 to 8192. The output becomes
  `002000` (= 4096*8192>>12 = 8192) instead of `000000` (old R16=0) or
  the original 4096 factor result.

```
program rewrite while busy: done=1 after ~6 cycles (unmodified would be 10)
uniform write u4 while busy: done=1 o0=002000 (expected 000000 if old R16=0, 002000 if updated to 8192)
```
The host write side of the bus can therefore corrupt both shader cores
(programs and uniforms are shared by the vertex and fragment cores) if a
write happens during a draw. `start` while busy is correctly ignored
(observed 11 cycles for a 10-NOP+HALT program), but that protection does not
cover the memory writes.

**Suggested fix:** Gate `pwe`/`uwe` with `!busy`, or expose/document a
strict idle-only upload protocol and enforce it in the host wrapper/tests.

---

## F6 (Low, confirmed) PC fall-through at 63 wraps; missing HALT runs forever

**Where:** `shader_core.sv:50-53` (`pc<=pc+1'b1` with 6-bit `pc`); no
terminal HALT handling at pc 63.

**Repro:** `docs/repro/shader_adv.cpp`:
```
HALT at pc63: done=1 cycles=1
NOP pc63 wraps to HALT pc0: done=1 cycles=2
```
HALT at address 63 works. A non-HALT at 63 wraps to address 0; if no HALT
exists in the 64-word program, `done` is never pulsed and both `xform`
and `gpu` wait forever. The data sheet/README should state that HALT is
mandatory (or the core should stop at the PC wrap and pulse done).

**Suggested fix:** Either wrap-stop with `done` at pc==63 when the
instruction is not HALT, or document and test the HALT requirement.

---

## F7 (Low, confirmed) `dash_host` cannot enable the hardware clipper; v0.8 host coverage is absent

**Where:** `host.sv:61`: `.xform_en(xform_r),.clip_en(1'b0),`; the CTRL
register bit map in `host.sv:125` has no clip bit, and `host_test.cpp`
only exercises the v0.7 clear/triangle/status/readback path. The new matrix
(0x50..0x5F), object (0x60..0x68), shader upload (0x70/0x74/0x78/0x7C) and
CTRL bits (vsh/fsh/entries at 16,17,23:18,29:24) are implemented but not
covered by the repository test.

**Repro/check:** `docs/repro/host_adv.cpp` (linked against
`obj_host/Vdash_host__ALL.a`):
```
CTRL write=15af9afe read=15af9afe MATCH
matrix/object readback mismatches=0
shptr set 3e read 3e
after prog write shptr read 3f
shidx write 1f read 1f (valid range 0..19)
```
Readback of the new CTRL bits, matrix and object registers works, but the
clipper cannot be reached through this wrapper.

**Suggested fix:** Add a CTRL clip-enable bit routed to `clip_en`, update
the host register documentation, clamp/validate `shidx` to 0..19, and add
host tests for matrix/object/shader registers and a clipped draw.

---

## F8 (Low, confirmed) Documentation/evidence claims vs code and coverage

1. `evidence/v0.8/xform.txt` states screen coordinates are "clamped to
   0..1023". `xform.sv:104-105` clamps to 2047, and `xform_test.cpp:59`
   still models 1023. The 11-bit widening was not reflected in the recorded
   xform evidence/model.
2. README's v0.8 clipping bullet says `clip_test.cpp` checks that
   "Attributes interpolate linearly in the correct space." The test compares
   only coverage/colour against `ref_cover`/`ref_frame` (constant colour,
   flat depth and light); no attribute is inspected. F3 demonstrates a real
   attribute failure at that boundary.
3. README says `make test720` "builds and runs the clear/clip and texture
   suites at 1280x720". `res480.cpp` never sets `clip_en` (the clipper is
   unreachable there); "clipping" in its output refers only to raster
   discard of off-screen pixels, and `clip_test.cpp` is only built at
   240x160. No hardware-clipper test exists above 240x160; F2 shows the
   clipper is broken at 1280x720.
4. `raster.sv:2` says "resolutions up to 2048 x 2048", but `gpu.sv` uses
   `W11=11'(W)` / `H11=11'(H)` and 11-bit coordinates (0..2047); W=2048
   truncates `W11` to 0, so 2048x2048 is not supported. The README itself
   correctly says max 2047, so the source comment is wrong.
5. README's shader test summary is satisfied only by the existing constant
   colour/UV tests; it does not cover per-fragment varying inputs, which is
   why F1 survives the suite. Demo scene 10 uses the affected fragment path.
6. The README baseline/evidence test outputs match what was run, except for
   the coverage characterizations above (verified `clip_test` 39/786 and
   82/710 boundary counts match `evidence/v0.8/results.txt`).

**Suggested fix:** Update the stale evidence/model comments, qualify
"clip" in test720, add real hardware-clip tests at multiple resolutions,
and add attribute assertions to `clip_test`.

---

## F9 (Low, suspected) `dash_host` ignores its `rd` input

**Where:** `host.sv:12-13` declares `rd` but the `always_comb` read
multiplexer at `host.sv:124-...` never references `rd`; `rdata` is driven
from `addr` alone. `host_adv` observes:
```
CTRL read with rd=0: 15af9afe
```
If the integration bus requires `rdata` to be zero/qualified when `rd=0`,
this is a protocol violation. If combinational read data independent of
`rd` is intentional, it is only a documentation gap.

**Suggested fix:** Gate the read multiplexer with `rd` (or document that
`rdata` is always valid for `addr`).

---

## Areas checked with no confirmed issue found

- **Clipper triangle-count buffer / `lnext` overflow:** The RTL uses a
  12-entry `lcur/lnext` and writes `lnext[ln+1]` with no bounds guard.
  I modeled the exact RTL ordering (including the double-packed near-clip
  ordering through `pj0/pj1`), searched 10,000,000 random 3D/viewport
  triangles with the exact integer algorithm, and found a maximum of 12
  output triangles; the RTL direct test reaches exactly 12
  (`docs/repro/results.txt`, "12-triangle viewport case", ntri=12) and all
  writes stay within indices 0..11. No overflow was found, but the buffer is
  exactly at capacity: add an assertion/guard or widen the buffer before
  changing triangulation.
- **Clipper near/viewport plane math:** all-inside/trivial accept,
  all-outside, crossing `dA==dB` (impossible for a true inside/outside
  crossing), polygon vertex count n<=4, forced boundary coordinates, and
  signed truncation direction were inspected; the RTL uses 64-bit
  intermediates for `sv_cross` (Verilator generated code shows
  `VL_EXTENDS_QI(64,24,...)`), and a huge-span triangle (+5M..-5M screen
  x) clipped plausibly. The 24-bit projection overflow at >240 widths is
  F2, not an intermediate-width bug.
- **Clipper attributes (non-overflow path):** The near-plane parameter
  `lb=t*wB/256` is the correct screen-linear extrapolation parameter for
  `{light,depth,iw,vw,uw}`; in-range tests/derivation agree. The bug is
  the 16-bit wrap in F3.
- **GPU clip controller:** `clip_start_r` is a one-cycle pulse;
  `clip_done`, `clip_otri` and `clip_ntri` are sampled after `S_EMIT`;
  `cstate` C_IDLE/C_LAUNCH/C_RUN per-triangle reload and pipeline drain
  match; `clip_test`'s near-clip quad (2 clipped triangles) passes; a
  custom test (`docs/repro/gpu_vshclip.cpp`) compared fixed-xform+clip
  versus vertex-shader+clip for a near-plane crossing, holding `clip_en`
  for the whole command: `mismatches=0` both held and with the testbench's
  deassert style. No controller race was confirmed. Caveat:
  `clip_test.cpp` deasserts `clip_en` immediately after the start pulse,
  so it does not exercise the `clip_mode=1` early-exit path; the custom
  test held it and matched.
- **Raster 11-bit arithmetic:** Custom `docs/repro/raster_adv.cpp` tests
  six extreme 2047-coordinate triangles against an independent half-plane
  reference; all 6,286,337 covered pixels matched with no duplicates or
  out-of-range coordinates. The repository's own tests only use
  coordinates up to ~600 (`test.cpp` 0..255, `res480.cpp` triangle
  (100..600), `texture.inc` <=230), so 11-bit coordinate coverage in
  `make test` is thin; recommend adding the extreme cases.
- **Shader core valid behavior:** u0..u3 -> R4..R7 and u4..u19 -> R16..R31
  mapping matches docs, assembler and `shader_test`; min/max/add/sub are
  signed as documented; `start` while busy is ignored; HALT at pc 63 works;
  `shader_asm` mapping/assembly: a Python reimplementation of
  `tools/shader_asm.rs` produces 44 words identical to
  `evidence/v0.8/demo_prog.hex`. Actual `rustc` execution was skipped
  because the installed rustup has no configured toolchain.
- **Host register readback:** CTRL, matrix 0x50..0x5F, object 0x60..0x68,
  shader pointer 0x70, program auto-increment 0x74 and uniform index 0x78
  read back correctly (`docs/repro/host_adv.cpp`); the `rd` issue is F9
  and the clip-enable gap is F7.
- **Baseline suite:** `make test VERILATOR=verilator-cli` results are in
  `make_test2.log` (summarized below). All pre-existing tests pass; their
  passing is not coverage of the confirmed failures above.
- **Evidence/links checked:** `evidence/v0.8/results.txt`,
  `shader.txt`, `xform.txt`, `demo_prog.hex` and the source claims were
  read and compared; feature code exists as claimed except for the doc
  inaccuracies in F8. No FPGA map/route or demo reel was re-run in this
  review (out of scope; evidence says those were not re-run for v0.8
  increment either, except clip/demo claims).

---

## Baseline command and result

```
cd /workspace/swarm/review/repo
make test VERILATOR=verilator-cli
```
Clean run: **EXIT:0, 17 PASS lines**, including test480 and test720 (`obj720`
was rebuilt fresh from the v0.8 sources during this run). PASS summary is in
`docs/repro/baseline_test.txt`; full log is `/workspace/swarm/review/make_test2.log`.
The `gpu720_wrap` repro was re-linked against the freshly rebuilt
`obj720/Vgpu__ALL.a` and reproduced the same 22,480-pixel draw.

```
PASS 255 triangles, 1266954 accepted pixels
PASS xform: 16 random MVP triangles match fixed-point model, max float error 0.50 px
PASS shaders: vertex shader geometry, shader light, fragment pass/tint/invert, textured fragment
  viewport clip: mismatches=39 boundary=786
  near clip: mismatches=82 boundary=710
PASS parameter resolution clear, clipping and wide untextured draw   (1280x720)
PASS texture nearest, bilinear, wrap, clamp, alpha and 16-bit depth   (1280x720)
EXIT:0
```

## Reproduction files

- `docs/repro/gpu_adv.cpp` — F1 fragment shader stale output.
- `docs/repro/gpu_vshclip.cpp` — vsh+clip combined path check (pass).
- `docs/repro/gpu720_wrap.cpp` — F2 full GPU 1280x720 wrap.
- `docs/repro/clip_adv.cpp` — F3 attribute wrap, 12-triangle limit, clip-only tests.
- `docs/repro/clip_search.cpp` — exact RTL model search for clip triangle count.
- `docs/repro/clip_trace.cpp` — internal state trace used to validate the model.
- `docs/repro/shader_adv.cpp` — F4/F5/F6 shader hazards.
- `docs/repro/host_adv.cpp` — host readback / F7/F9.
- `docs/repro/raster_adv.cpp` — 11-bit raster extreme tests (pass).
- `docs/repro/results.txt` — captured outputs.
