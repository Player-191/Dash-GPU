# Pinedra GPU — Competitive Intelligence Brief

**Prepared for:** Dash-GPU v1.0 / "beat Pinedra" programme
**Date of evidence:** 2026-12-18 (latest upstream commit 10e9016, 2026-12-17; latest core release v1.6.3, 2026-12-10; SDK 0.5.81, 2026-12-13; ES2 profile draft 5, 2026-12-16)
**Author:** general worker (swarm), workdir /workspace/swarm/pinedra/ (Dash-GPU untouched, read-only)

---

## 0. Sources, method, and what is verified

| Source | How obtained | Reliability |
|---|---|---|
| https://pinedra.ai/specifications/ | **Direct fetch failed** (TLS reset from sandbox: <code>curl: (35) SSL_ERROR_SYSCALL</code>; the web_fetch tool also failed). Page text recovered from the search index (web_search <code>site:pinedra.ai</code> and phrase queries) — quoted fragments in §3–§7 | High for the fragments; page may have more sections than recovered |
| https://pinedra.ai/, /releases/ | Search snippets only | Snippets |
| github.com/catallo/pinedra-gpu | <code>git clone --depth 1</code> → /workspace/swarm/pinedra/repos/pinedra-gpu (587 files) | **Primary, verified locally** |
| Repo docs | <code>doc/SPEC.md</code> (167 KB, "Version 0.1 (draft)"), <code>doc/CORE.md</code>, <code>doc/TIMING.md</code>, <code>doc/SPEC_ES2.md</code>, <code>doc/FRAMEWORK_INTERFACE.md</code>, <code>sdk/docs/02-the-gpu.md</code>, <code>sdk/CHANGELOG.md</code>, <code>NOTICE.md</code>, <code>README.md</code>, <code>.github/workflows/ci.yml</code> | Primary |
| GitHub Releases API | v1.6.3 and v1.6.2 notes read in full | Primary |
| Patreon / MiSTer forum posts | Search snippets (launch announcement, 125 MHz post) | Secondary, marketing |

**Items that could NOT be verified** (marked with a warning triangle in the text): the full text of pinedra.ai beyond indexed fragments; three documents cited repeatedly by SPEC/TIMING — <code>doc/BUDGET.md</code>, <code>doc/WORKLOADS.md</code>, <code>doc/TIMING_LOG.md</code> — **are not in the repository** (checked: not present under <code>doc/</code> or anywhere in the tree), so any number attributed to them (overdraw ratios, Fmax logs, per-change clock deltas) is second-hand from SPEC/TIMING/FRAMEWORK text. "120 fps Quake II" style figures are vendor-reported real-hardware timedemos, not independently reproduced here.

---

## 1. Identity and status at a glance

| Item | Value | Source |
|---|---|---|
| What | Fixed-function 3D GPU, "OpenGL ES 1.1 class", clean-room, written from scratch. Rasterisation half of the pipeline in hardware; transform, lighting, clipping stay on the ARM in the driver | README, specs page |
| Name origin | "Pineda" (rasterisation algorithm) + "polyhedra" | specs page |
| First target | Terasic DE10-Nano (MiSTer), Intel Cyclone V SE 5CSEBA6U23I7, no add-on SDRAM | README |
| Core clock | **100 MHz design clock** (D16); shipped also as a **125 MHz** build since core 1.6.3 (macro PND_CLK125; 25 MHz pixel timing kept for scanout/analog) | README, release v1.6.3, FRAMEWORK_INTERFACE §29 |
| Host | ARM Cortex-A9 dual @ 800 MHz (1000/1200 MHz option PND_CPU_MHZ); driver on its own thread on core 2 | sdk/02-the-gpu.md |
| API | OpenGL 1.x (**392 of OpenGL 1.0–1.5's 486 functions**) and OpenGL ES 1.1; plus an in-progress **OpenGL ES 2.0 profile** (SPEC_ES2.md, draft 5) | specs page, SPEC_ES2 |
| Core version | **1.6.3** (released 2026-12-10). 100 MHz build seed 667: 41,170 ALMs; 125 MHz build seed 1821: 41,313 ALMs | Release v1.6.3 |
| Driver / SDK | 0.5.81 (2026-12-13); driver is still 0.5.x, "1.0.0 freezes pinedra.h" | sdk/CHANGELOG.md |
| Repo shape | 61 .sv files, 15,532 lines RTL; 41 model .py; 23 test .py; 47 sim/ bench dirs; driver 2.7 MB; docs 489 KB | local count |
| Ecosystem | "Pinedra Collection" (games/apps launcher, separate repo), SDK with porters' guide (sdk/docs/), release .rbf cores (100 and 125 MHz), pinedra-driver history repo (to 0.5.81) | README, release notes |
| Licences | Core, model, tools: **GPL-3.0**. Driver, SDK, runtime, ports: **LGPL-3.0**. doc/SPEC.md, CORE.md, architecture.svg: both. Intel-generated Qsys IP: Intel terms. SDL2 patch: zlib; DejaVu font; branding assets own terms | NOTICE.md |

Contrast: **Dash-GPU has no LICENSE/COPYING file** at commit 8ec4ec1 (verified by directory listing). Pinedra's GPL-3.0 core is copyleft: any code copied from it into Dash would force Dash's core to be GPL-3.0 — treat Pinedra source as a specification, not a source of code.

---

## 2. Architecture (exact)

### 2.1 Host / GPU split (SPEC §4.1)
- **HOST (ARM, driver = libGL.so.1):** matrix stacks, transform, lighting, user-plane near/far clipping, w-divide, vertex fetch/streaming arrays, viewport mapping, per-vertex fog, flat-shading provoking vertex, texgen, points/lines→triangles, display lists, texture upload/format conversion/mips, palette decompression, state tracking.
- **PINEDRA (FPGA):** command processor (ring in DDR3), vertex fetch (streamed arrays), **triangle setup (binary32 → planes)**, **binning into 32×32 tiles**, per tile: **Pineda raster in 2×2 quads**, plane evaluation, **1/w division**, texture unit ×2 stages, trilinear, texture environment, fog, alpha test, early depth rejection, 24-bit depth/8-bit stencil tests, blending, logic ops, colour write masks, multisampling, resolve/write-out, scan-out.
- Host cost budget (P3): ≤ 40 bytes per vertex to memory, no per-triangle host arithmetic. Per frame: up to 8 MB vertex data, ~4,000 state changes tracked.

### 2.2 Pipeline, block by block (RTL: rtl/)

| Block | Files | Key facts |
|---|---|---|
| Command processor | core/cmd_proc.sv | Command ring in DDR3; packets (§7); fences; **frames in flight**: bins next frame while current renders (D19); measured heavy Quake II frames **11.9–21.2 % shorter**, Descent 2.5–4.5 % (attributed to BUDGET.md, not in repo) |
| Vertex fetch | core/vtx_fetch.sv | Streaming vertex arrays, formats 0/1; attributes: z (U24), 1/w (binary32), s,t per stage, r,g,b,a UNORM8, fog f UNORM8 |
| Triangle setup | setup/setup_fp.sv (binary32 with FTZ, no FMA; f32_add, f32_mul), setup/setup_int.sv, ucode (setup_ucode.py/.hex/.sv) | IEEE single-precision planes; edge functions, culling, polygon offset; ≈70 binary32 ops per triangle (Z, W, 5 C, 4 T planes); one shared FP mul/add/div unit; **≤120 clocks/tri → ≥830 k tris/s @100 MHz**; built: **2,539 ALMs, 42 M10K, 2 DSP, 130 MHz alone** (2026-10-25) |
| Binning | core/binner.sv | **Tiles 32×32 px**. Primitive appended to the list of every tile intersecting its bounding box (optional BINNER_TILE_TEST: skip tiles wholly outside an edge). Bin heap in DDR: **128 MB default** (16–192 MB, PND_BIN_MB, from identity level 14; up to 256 MB half). Tile table tiles_x×tiles_y × 4 B; list chunks 64 B (15 entries + next-chunk pointer); **records 256 / 320 / 384 B** (untextured 30 words=4 lines, 1 stage 36/5, 2 stages 42/6); records by 22-bit line offset, chunks by 18-bit. Each tile's state (first/current chunk, entries used: 40 bits/tile) on chip. Chunks grow up from 0x104000, records down from half end. **Bin overflow: shipping core drops the record, sets flag 0x18[32] — the deterministic spill path of SPEC §9.4 is NOT implemented.** Record kept per triangle, referenced from every touched tile |
| Rasteriser | raster/quad_coverage.sv, quad_planes.sv, record_prep.sv | **Pineda edge functions in 2×2 pixel quads**, quad-aligned to even coords; live quad = any sample of any of its 4 pixels covered; all 4 pixels evaluated through interpolation/texturing (helper pixels write nothing). **1/16 px subpixel** (vertex 1/256 px, D2), OpenGL fill rule (top-left), **guard band ±8192 px** (no x/y host clipping). 2× MSAA samples at (64,64) and (192,192) in 1/256 px (D29, 2× since 2026-11-17; 4× rotated-grid before). Benches: sim/quad_coverage, quad_planes, tile, tile_px. **Throughput: 1 quad per 2 clocks = 200 M px/s @100 MHz** (4 px / 2 clk) |
| Interpolation / perspective divide | interp/persp_divide.sv, recip27.sv, recip_table.sv | Per pixel: 1/w, s/w, t/w ×2 stages, five colour/fog planes — **S1.31 block-floating** mantissas (48-bit adds); reciprocal = **256-entry table + 2 Newton steps**; **27-bit arithmetic (D17)** (U1.26/S1.26, 27-bit reciprocal; replaced 32-bit because a 32×32 product = 3 DSP / 2 stages). Colours screen-linear since D28 (no divide); fog perspective-correct |
| Texture unit | texture/tex_unit.sv, tex_lod.sv, tex_tap.sv, tex_cache.sv, tex_decode.sv, bilinear.sv, lerp8.sv, lerp8x2.sv | **Two texture stages, same hardware time-multiplexed** (D10); since D28 both stages pass in the same clock. One tex_lod (9 stages, 1 quad/clk, 140 MHz, 2,120 ALMs for LOD + 2 tap units), two tex_tap (6 stages/px). **Pass generator**: per row with a covered pixel, one pass per enabled stage and level (two for trilinear). **Cache**: 4 banks keyed by texel parity (i&1, j&1) so a bilinear footprint's 4 taps are 4 different banks; two copies (one per pixel) |
| Texture cache | tex_cache.sv | Header: **16 KB, 4-way, 64-byte lines** (64 sets × 4 ways × 64 B), **in-order, non-blocking** (Igehy–Eldridge–Proudfoot prefetch design without refcounts). Lookup pipeline L0–L4, never drops lookups; miss takes a way at once (round-robin), tag written before lookup; tag word 25 bits (21+4 pending); **two slots per way** (512 lines resident/copy); queue 512 pairs; fill table 32 lines, 8 reads out. **As built: 2,930 ALMs, 117 M10K, 140.8 MHz** (was 4,152 ALMs/105 M10K/121.2 MHz). With 2 slots/way × 4 ways × 64 sets = 512 lines = 32 KB/copy → **64 KB aggregate over the two copies** (matches SPEC §10 "64 KB in 8 banks ≈ 52 M10K"; way-count wording differs — inferred, not stated) |
| Cache measurement | SPEC §10, TIMING §3.6 | A quad touches **1.1–1.8 distinct 64-B lines per stage**; ≤4 lines in >99.9 % of quads; line miss rate 1–4 % for 16–64 KB; 64 KB saves a quarter of 16 KB's misses; DDR traffic 25–150 MB/s @60 fps |
| Filtering | bilinear.sv, lerp8.sv, lerp8x2.sv | Bilinear = 3 lerp8 per channel × 4 channels × 2 px = **24 lerp8/clk**, each a 3-stage pipeline (mag-of-diff, 8×8 unsigned product **in ALMs**, rounding add). **Built: 152 MHz, 1,491 ALMs, 0 DSP, bit-exact.** Trilinear = same hardware twice (quad per 4 clocks). Two filter pipes, **each one bilinear pixel per clock, 8 texel reads per clock** from the 8-bank cache. **Throughput: 1 quad/2 clk single-stage (200 M px/s), 1 quad/4 clk two-stage or trilinear (100 M px/s) @100 MHz** |
| Format decode | tex_decode.sv | 8 decoders/clk; P8 palette as M10K lookup; formats expand to RGBA8 (see §3.2) |
| TexEnv / fog / alpha | shade/texenv.sv, fog_alpha.sv | Full GL ES 1.1 TexEnv incl. COMBINE, DOT3; fog; alpha test (8 functions); scissor |
| Per-sample ops | tile/tile_lane.sv, tile_pixel_lane.sv, depth_copy.sv | 24-bit depth (8 funcs), 8-bit stencil (all ops), blending (all ES 1.1 factors + constant colour, ADD/SUBTRACT/REVERSE_SUBTRACT), logic ops, colour write mask; **early depth rejection** per-sample ahead of texture (§9.10.8; depth-failed quad costs no texture cycles); MSAA 2×, alpha-to-coverage, sample coverage, resolved on write-out |
| Tile buffer | tile lanes | **32×32 × 2 samples × (4 B colour + 4 B Z/stencil) = 16 KB, double-buffered 32 KB (≈26 M10K)**; colour samples loaded from the framebuffer at first touch of a tile, except full-clear first record or DISCARD frames; depth/stencil live only in tiles (never in DRAM) |
| Resolve / write-out | core/tile_renderer.sv, scanout | **2 pixels/clk streaming**, 512 clocks per 32×32 tile each way, overlapped with rendering the next tile; four framebuffers in turn; 1080p = 2,040 tiles = 1.04 M clocks resolve; cleared 1024×768 0.39 M clocks; 60 Hz frame = 1.67 M clocks @100 MHz |
| Scan-out / framework | fpga/own/ (own MiSTer framework, from scratch) | HDMI with scaling, analog video (15 kHz 480i, 240p), sound, OSD, control; 25 DSP / 35 M10K / ~7,006 ALMs before the GPU starts; GPU ~85 % of chip ALMs |

### 2.3 Pixel pipelines — count and width
- **Two pixel pipelines**, the **even and the odd columns** side by side, **two pixels per clock** (specs page, README).
- The texture unit has **two filter pipes** (one bilinear pixel per clock each) and **two copies of the 4-bank cache**, 8 texel reads/clk.
- Rasteriser: one **quad (4 px) per 2 clocks**; texture: quad per 2 clocks (1 stage) / per 4 clocks (2 stages or trilinear) — the raster rate is the ceiling and texturing matches it (D13).

### 2.4 Memory model
- The board's 1 GB DDR3, **shared with the ARM**; the GPU has its own region; **no add-on SDRAM**.
- Regions (all host-visible DRAM): command ring (host→GPU), vertex ring (host→GPU), texture heap (host→GPU, ~168–184 MB), framebuffers (GPU→scanout/host; up to 4; RGBA8888; up to 2048×2048), fence words, **bin heap (GPU only; 128 MB default)**. No fixed memory map in SPEC; the MiSTer integration fixes one in doc/CORE.md (e.g. bin heap 0x2400_0000–0x2FFF_FFFF at 128 MB; texture heap 184 MB from 0x3400_0000 at level ≥14).
- **Framebuffer traffic** (SPEC §10): resolve 500 MB/s, scan-out 500 MB/s, +500 MB/s if tiles are loaded; **DE10-Nano DDR3 3.2 GB/s theoretical**; the core reaches it through one 64-bit port **measured ≈785 MB/s in each direction at once** (TIMING_LOG, not in repo).
- Bit-exact **memory layout**: textures in **64-byte blocks** (one block = one DRAM burst = one cache line; bilinear footprint touches ≤4 lines); bin records 64-byte aligned; all structures little-endian 64-bit words (doc/CORE.md).
- Texture formats 0–8 (see §3.2).

### 2.5 Clocking and timing closure (TIMING.md)
- Rules: products only in DSP (27×27 max, one block each whatever the width — Quartus 17 does not pack 9×9: measured); DSP 27×27 226 MHz, 18×18 4.1 ns, 9×9 3.6 ns; 32×32 product = 3 DSP/6.4 ns (avoided by D17); 8×8 in ALMs 5.5 ns / 35 ALMs; M10K registered read = 2-cycle, 4096×64 bank 3.8 ns, block limit 240 MHz; 8-bank M10K crossbar 4.4 ns/176 MHz/495 ALMs; M10K RMW loop 4.2 ns/183 MHz.
- Closure workflow: per-block **Fmax probes** (tools/probe/fmax/, rtl/probe/fmax/), fitter **seed sweeps** (tools/probe/own_sweep.sh, ssh build host PND_BUILD_HOST), **build.sh asm fails when timing is not met (exit 2)**, Pinedra.sdc.
- **125 MHz core** = same design + Verilog macro PND_CLK125; PLL makes 125 MHz (250 MHz 3rd output); sdc analyses 100 MHz where the PLL makes 125; scanout and video meter keep 25 MHz pixel timing; the core **reports its clock** at 0x58[63:48] (125, or 0 = 100 MHz); driver ≥0.5.78 reads it; sim/own_ana make run125 bench.

### 2.6 ES 2.0 profile (in progress, SPEC_ES2.md draft 5, 2026-12-16, issue #10)
Optional second build of the core. "What is not mentioned is as in SPEC.md". Status marks: built / model / draft / open.
- **Program machine (built):** works on **quads of 2×2 pixels** (4-wide SIMD), 16 registers × 4 f24 per pixel, **1,024 instructions**, **256 uniform slots** of four f24, **four state slots**; inputs in registers; END returns colour; **no branches** (compiler runs both sides and selects); LOOP n to ENDLOOP (1..255, one level), BRK, KILL; instructions 73 bits in 16-byte words; banks 4 × (256 instr, 64 slots).
- **Instruction set:** kinds ALU / SCL / TEX / KILL / LOOP / BRK / ENDLOOP / END; ops: a*b+c, min, max, select, a<b, a>=b, floor, mul; SCL: 1/x, 1/sqrt(|x|), 2^x, log2(|x|), **dFdx/dFdy**, **DOT3** (rounded once); TEX with result as next coordinate and LOD-bias bit.
- **Numbers (built):** **f24** = 1 sign, 7 exponent (bias 63), 16 mantissa; no Inf/NaN/subnormal; range ≈2^-62..2^64; relative precision 2^-17 (GLES2 mediump asks 2^-10). MADD keeps 20 product bits, 24 aligned, one rounding half-up.
- **Varyings (built):** ≤8 varyings, all perspective-correct (colours too); vertex ≤144 B; gl_FragCoord, gl_FrontFacing; records 15+3n words (2–14 lines).
- **Gone vs GL core:** 2× MSAA (one sample at centre), fog/TexEnv/alpha test/logic ops (program does it); registers 0x08, 0x0B, 0x0D–0x17, 0x1B reserved.
- **Driver (built):** Mesa 21.3.9 built with the Pinedra driver in the driver/es2/ build container; C model model/es2_c/; 12 ES2 Verilator benches in CI (es2_lane … es2_top) — **the ES2 workstream is already in RTL and CI**, not vapour.

---

## 3. Feature list (specs page "Rendering features" + SPEC F1–F16)

### 3.1 Pipeline features
- **Command processor:** ring, fences, next frame binned while current renders.
- **Triangle setup:** edge functions and attribute planes in single-precision FP; culling; polygon offset.
- **Rasteriser:** Pineda edge functions in 2×2 quads; 1/16 px subpixel; OpenGL fill rule; **guard band ±8192 px** (no x/y host clipping); scissor substitute at viewport edges (D26); points/lines→triangles on host.
- **Interpolation:** perspective-correct tex coords and fog; colours screen-linear (ES 1.1 allows); projective tex coords; texgen (OBJECT_LINEAR, EYE_LINEAR, SPHERE_MAP) on host.
- **Texturing:** **two texture stages**; nearest, bilinear, trilinear, **all mipmap modes**; repeat, clamp-to-edge, mirrored repeat; **sizes up to 2048×2048** (power of two; non-POT padded/resampled by driver); texture cache.
- **Texture formats:** RGBA8888, RGB565, RGBA5551, RGBA4444, L8, A8, LA88, **P8 (8-bit palette)**, **format 8 = framebuffer ARGB8888 rows (render target as texture, D25)**.
- **TexEnv:** full GL ES 1.1, **COMBINE, DOT3**.
- **Per fragment:** fog, alpha test (8 functions), scissor, early depth rejection.
- **Per sample:** **24-bit depth** (8 functions, write mask, polygon offset), **8-bit stencil** (all ops/masks), **blending** (all ES 1.1 factors + constant colour, ADD/SUBTRACT/REVERSE_SUBTRACT), **logic ops**, colour write masks.
- **AA:** **2× MSAA**, alpha-to-coverage, sample coverage, resolved on write-out, switchable per frame.
- **Ordering:** per pixel, everything in submission order (F14); fence after a frame guarantees completion; **ordered translucency** (D45, driver orders/cuts translucent triangles back to front).
- **Clears:** fast clears per tile; a window-filling rectangle is drawn as a clear (D46); first clear of a frame effectively free (tiles start cleared; full-clear load skip).
- **Write-out:** two pixels/clk, enough for 1920×1080 @60; four framebuffers in turn.
- **User clip planes:** six (F15).
- **Window-space vertices, point sprites/point size arrays** (D45, D52).
- **Determinism:** F14; spec's bin-overflow spill (D9) is NOT in the shipping core (see §6).

### 3.2 Texture formats and expansion (SPEC §8.3)
Formats 0–7 + P8 → RGBA8 expansion; 8 = framebuffer word 0xAARRGGBB in rows (bank = (u + 2·(v&1)) mod 4); blocks 64 B.

### 3.3 Not in the GL core
- No programmable shaders in the GL core ("§3.4 excludes programs for pixels"); transform/light/clip on the ARM; **no secondary colour / GL_COLOR_SUM** (D27: removed, not drawn at all); no host-plane math, no retained vertex buffers (D11); no 240p native rendering (D15: 240p left to the scaler; required sizes 480p→1080p incl. 1280×1024); no 4× MSAA since D29.

---

## 4. ALL published performance numbers

### 4.1 Headline / nominal rates (px/clk × clock; specs page states the 100 MHz set, README the 125 MHz set)

| Metric | @100 MHz (design) | @125 MHz (build) | Source |
|---|---|---|---|
| Pixel rate, **1 bilinear stage** | **200 M px/s** (2 px/clk) | **250 M px/s** | specs page / README |
| Pixel rate, **2 stages or trilinear** | **100 M px/s** (quad per 4 clk) | **125 M px/s** | specs page / README |
| Bilinear **texel reads/s** (cache) | **800 M/s** (8/clk) | **1,000 M/s** | specs page / README |
| Raster/depth | 1 quad (4 px) per 2 clocks → 200 M px/s = **800 M samples/s** (SPEC table says 16 samples/quad — stale, predates 2× MSAA D29; at 2 samples it is 400 M samples/s) | 250 M px/s | SPEC §10 |
| Triangle setup | **≥800 k tris/s; "about 0.8 M"** (1 tri / ≤120 clk) | **~1 M tris/s** | specs page / README |
| Write-out / resolve | **≥125 M px/s** (2 px/clk; 512 clk/tile each way) | 250 M px/s | SPEC P5 |
| Filter pipes | 2 pipes × 1 bilinear px/clk × 4 taps = 8 texel reads/clk | — | SPEC §10 |
| Bilinear filter cost | 24 lerp8/clk; 1,491 ALMs; 0 DSP; 152 MHz | — | TIMING §3.6 |

### 4.2 Measured on real hardware (vendor-reported timedemos)
Specs page "Performance" — **core 1.4.1 (27 Nov), VSync off, ARM at 1000 MHz**:

| Game | 640×480 fps | 1024×768 fps |
|---|---|---|
| Doom (PrBoom+) | 174.8 | 94.4 |
| Duke Nukem 3D (EDuke32) | 177.0 | 113.1 |
| Quake (QuakeSpasm) | 113.5 | 68.7 |
| Quake II (Yamagi) | 123.2 | 63.9 |
| Quake III Arena (ioquake3) | 94.3 | 49.0 |

- 1440×1080, **core 1.3.0, ARM 800 MHz**: Doom 48, Quake 39, Quake II 36, Quake III 26 fps.
- "At 640×480 most games are limited by the ARM, not the GPU."
- **125 MHz gain** (SDK 0.5.81 notes / sdk/02-the-gpu.md): Quake III timedemo 1024×768 **59 fps instead of 49**; Doom **117 instead of 94**; **~10 %** at 640×480 (ARM-bound more often). Release note: "about 20 % faster in frames the GPU is busy with".
- 2D (sdk/10-2d.md, SDL2 bench, device): 600 big blended triangles (geometry) 26.3 ms GPU vs 676.7 ms software (25.7×); colormod 13.3×; blend_mul 9.2×; fillrect_blend 4.1×; readpixels 17.1 ms vs 10.9 ms (slower); 5,000 points slower than CPU; 5.5 ms/frame is the display floor (4 framebuffers).
- Other port fps at 640×480 (sdk/02-the-gpu.md): Quake II timedemo ~120; Elite Force demo ~50; Serious Sam Karnak ~37 (CPU-bound).
- Patreon "Smoothness" post (older SDK): Quake II 107 vs 82 fps at 640×480, 77 vs 67 at 800×600, 53 vs 48 at 1024×768. Very old pre-open-source numbers: Q2 81.9/67.6/48.6/42.2 at 640×480/800×600/1024×768/1280×720; Q3 66.0/49.5/35.0/31.5; Descent II 161.0/132.3/91.4/78.5.

### 4.3 Workload measurements used for sizing (from SPEC/TIMING text; originals in missing BUDGET/WORKLOADS docs — unverified)
- Shading overdraw: **Quake II ≈ 2.5** shaded px per screen px through two stages (2.0–3.1 over 5 frames); **Descent ≈ 3.2** through one stage (2.6–3.9).
- Early-Z: Quake II **11–37 % of shaded pixels and 14–42 % of quads fail depth**; Descent (back-to-front) gains nothing.
- Quake III: 112 state packets/frame (twice Q2), 3.2–3.8 shaded px/screen px, depth EQUAL per stage.
- Shaded px/s demand at 60 Hz: Q2 two-stage 46 M (640×480), 72 M, 118 M, 138 M (1280×720), 197 M, 311 M (1080p); Descent one-stage 59 / 92 / 150 / 177 / 252 / 398 M vs 200 M rate (100 MHz) and 100 M (Q2).
- Resolutions: at 100 MHz Descent 1024×768 @60 with 25 % margin; Q2 reaches it with early Z (118 M → 70–100 M); **1280×1024: Descent ~48 fps, Q2 30–45 fps; 1080p both fill-bound 20–30 fps**; 1080p60 only for light scenes. At the 62.5 MHz fallback only 800×600 fits.
- Cache: quad touches 1.1–1.8 distinct 64-B lines/stage; line miss 1–4 %; DDR traffic 25–150 MB/s @60 fps; 16→64 KB saves 25 % misses.
- Textures: 64×64 RGBA define + draw ~50 µs; 128×128 ~170 µs (driver).
- Driver: draw call ~10 µs (4 µs app thread); extra vertex <1 µs; 200 draws = 2 ms driver thread.
- Fill costs: full-screen layer ~3 ms @640×480, 9 ms @1280×720, 20 ms @1080p; 1080p frames ~20 ms even nearly empty; clear after drawing ~2 ms @640×480.
- Per-block Fmax/area measurements in TIMING.md: setup 130 MHz 2,539 ALMs 42 M10K 2 DSP; cache 140.8 MHz 2,930 ALMs 117 M10K; filter 152 MHz 1,491 ALMs; stepper/dividers 17 clocks, 10–11 DSP blocks each; tile lanes 2,180 ALMs + 26 M10K per lane (two lanes 4,360 ALMs).
- Bin heap capacity: a 64 MB half holds ~170,000 two-texture triangles or 250,000 untextured (D33); 128 MB default.

### 4.4 Resource usage

| Core | ALMs | RAM blocks | DSP | Build |
|---|---|---|---|---|
| **1.6.2** (100 MHz) | **41,305 / 41,910 (98.56 %, "99 %")** | **553 / 553** | **112 / 112** | Quartus Prime Lite 17.0.2, seed 210 |
| **1.6.3** (100 MHz) | 41,170 / 41,910 (98 %) | 553 / 553 | 112 / 112 | seed 667 |
| **1.6.3** (125 MHz, PND_CLK125) | **41,313 / 41,910 (99 %)** | 553 / 553 | 112 / 112 | seed 1821; "timing is met at 125 MHz on every clock" |
| Split (core 1.6.2) | GPU (core_top) ≈ 85 % of chip ALMs (≈35,600); framework ~7,006 ALMs | GPU **518**, framework **35** → 553 | GPU **87**, framework **25** → 112 | specs page |
| Pre-core framework cost (probe-1) | 7,006 ALMs | 38 M10K | 32 DSP | TIMING.md |
| Budget the design planned for | ≤25,000 ALMs | ≤400 M10K | ≤80 DSP | TIMING.md — **exceeded 1.6× on ALMs, 1.38× RAM, 1.4× DSP**; "all 553 RAM blocks of core 1.0.0 are in use" |

Cyclone V SE 5CSEBA6U23I7 totals: **41,910 ALMs, 553 M10K (5.57 Mbit), 112 DSP** (TIMING.md). For scale vs Dash's ECP5 85F: 41,910 ALM ≈ 83,800 LUT4-equivalents (ECP5 85F has 83,640 LUT4/FF); Pinedra's 5.57 Mbit vs ECP5 85F's 208 × 18 Kbit = 3.74 Mbit — **Pinedra's design uses ~1.5× the entire ECP5-85F BRAM and ≈100 % of its logic-equivalent**, at 125 MHz.

---

## 5. Verification approach

1. **The model is the specification** (model/pinedra/, pure Python 3, no dependencies, 41 files, bit-exact). Every algorithm has a function of the same name; docstrings cite SPEC sections. model/pinedra/gl/ is the host side of the driver, which the C driver is a port of. ES2 model in model/pinedra/es2/ plus C model model/es2_c/.
2. **Property tests** (tests/, 23 files, tests/run_tests.py, pytest-compatible): watertight fill rule (shared-edge checkerboards, fans, slivers, all orientations, with/without MSAA), exactness of mul8/blend rounding, reciprocal precision, texture wrap/filter identities, TexEnv tables, determinism. Plus ES2 C-unit tests (es2_c_units.c, test_es2_c.py, test_es2_gl_core.py, test_es2_pixels.py).
3. **Golden scenes** (tests/scenes/): small scenes rendered to PNG with **recorded hashes**; render.py --update re-records, and "a change that alters a scene's picture says why in its commit message".
4. **RTL benches** (sim/, 47 dirs, each its own Makefile, Verilator 5.032 — pinned image verilator/verilator:v5.032): one per block plus whole-core and whole-framework; compare **bit-for-bit** against vectors the model writes or the model's picture of a whole frame; sim/ref/ holds earlier-version references for before/after benches. GL benches: f32, recip27, persp, lerp8x2, bilinear, texaddr, tex_decode, tex_cache, texenv, setup_fp, setup_unit, tile_renderer, core_ring, core_top, quad_coverage, quad_planes, tile, tile_px, scanout, ddr_probe; 12 ES2 benches; framework benches own_board, own_guard, own_mode, own_ctl, own_snd, own_osd, own_yc, own_vid, own_ar plus 3 long (own_top, own_flt, own_ana, 15+ min each).
5. **CI (.github/workflows/ci.yml)** on every PR/push: plan job (code vs docs-only skip); **model tests + golden scenes + ES2 C-model tests**; **28 GL/core/framework Verilator benches + 12 ES2 benches in a matrix**; **3 long whole-framework benches only on main/by hand**; driver host build (make -C driver) + host checks (packets against each other and against the model); ARM cross-build in the pinedra-arm container; secret scan. Specs page: "CI runs the model's tests and 28 Verilator benches on PRs that change code, and three long whole-framework benches on main."
6. **Driver checks** (driver/tools/*test.sh): "two ways of saying the same thing against each other, or the driver against the model"; pndreplay replays recorded call streams.
7. **Bring-up methodology:** RTL compares stage by stage against traces dumped by the model (--trace).
8. **Trace replay/comparison tools:** tools/replay_trace.py, tools/compare_png.py.
9. **Real game traces** (Quake II, DXX-Rebirth) recorded through the driver are replayed through the model to measure primitive/texel/bin rates **before RTL sizing is frozen** (measurement-driven design).
10. **Timing verification:** per-block Fmax probes (rtl/probe/fmax/ DUT list, harness), tools/probe/fmax_build.sh, seed sweeps across fitter seeds via ssh build host (own_sweep.sh), build.sh asm exits 2 on timing failure; "device acceptance" criteria from the predecessor's lessons.
11. **What is NOT verified publicly:** real-hardware fps numbers have no public scripts or timedemo repos in this repo (they rely on Pinedra Collection); the three measurement docs (BUDGET/WORKLOADS/TIMING_LOG) are absent.

---

## 6. License and benchmark caveats (read before quoting Pinedra numbers)

**Licence**
- **Core, model, tools: GPL-3.0** (COPYING); driver, SDK, runtime, ports: **LGPL-3.0** (COPYING.LESSER, with GPL base). doc/SPEC.md, doc/CORE.md, architecture.svg under both.
- Intel-generated Qsys IP (fpga/own/ip/) under **Intel's terms** (use to program Intel devices); two PLL-reconfig source files not copied (taken from the Quartus install).
- SDL2 patch zlib; DejaVu font licence; branding assets own terms; runtime downloads SDL2, SDL2_image/mixer, sdl12-compat, OpenAL Soft (LGPL 2+), Mesa GLU tessellator (SGI B 2.0), libvorbis (BSD), FreePats MIDI (GPL 2+).
- **Implication for Dash-GPU:** GPL-3 core = copyleft. Do not copy Pinedra RTL/model/tools into Dash unless Dash is GPL-3-compatible. LGPL driver can be linked against. The spec (SPEC.md, under both GPL/LGPL) is readable; the algorithms (Pineda, reciprocal + Newton, block-floating) are public-domain mathematics.
- **Dash-GPU currently has no licence file** → "all rights reserved" by default; a distribution risk before "v1.0".

**Benchmark caveats**
- **fps table is core 1.4.1 (27 Nov), not 1.6.3**; VSync off; ARM at 1000 MHz (above the default 800 MHz). 1440×1080 numbers are core 1.3.0 + ARM 800 MHz.
- **640×480 is ARM-limited** for most games ("At 640×480 most games are limited by the ARM, not the GPU") — those numbers measure driver/CPU, not the GPU; a GPU-to-GPU comparison at 640×480 is meaningless.
- Pinedra itself: "These are benchmark results, not a promise of the same frame rate in every scene." 125 MHz numbers: Q3 59 vs 49 fps (1024×768), Doom 117 vs 94; at 640×480 ~10 %.
- **Headline 200/250 M px/s is peak shaded pixels/s** (2 px/clk, full quads, cache hits, 1 bilinear stage). The SDK porters' guide says fill is "**about a pixel a clock**" (≈100–125 M screen px/s) — the difference is helper pixels in triangle-edge quads plus overdraw (2–3.2 shaded/screen px). 1080p ~20 ms even nearly empty; games at 1080p 20–30 fps; "plan for 640×480 to 1280×720 at 60 fps".
- Long thin diagonal triangles are expensive (walks bounding box per tile); a clear after drawing passes over every touched tile (~2 ms @640×480); points are 2 triangles each; read-back through an uncached mapping is slow.
- **Bin overflow drops records in the shipping core** (flag 0x18[32]); SPEC's deterministic spill is not implemented. A frame that overflows the 128 MB bin heap will be wrong (records silently dropped) — a real correctness caveat vs the spec's determinism claim.
- **Doc drift in the repo:** SPEC §10 still says "16 samples/quad" (4× MSAA era), "Texture cache 64 KB in 8 banks" vs tex_cache.sv header "16 KB, 4-way" (reconciled by two slots/way × two copies, inferred); SPEC_ES2 is draft 5 of 2026-12-16; SPEC is "version 0.1 (draft)". Treat SPEC §10 numbers as informative (the document says so).
- **Resources at 99 %** (41,313 / 41,910 ALMs) with a **seed-dependent fitter**; release notes name the seed; "Every board is a little different, so give players whose MiSTer shows wrong pixels or freezes at 125 MHz the 100 MHz one as well" → 125 MHz is not universally reliable across DE10-Nano boards.
- **125 MHz is not a redone design**; it is the 100 MHz design compiled with PND_CLK125 (PLL macro, sdc relaxation, 25 MHz pixel timing kept). "Timing is met at 125 MHz on every clock" per release note.
- Three referenced measurement docs (BUDGET.md, WORKLOADS.md, TIMING_LOG.md) are absent from the repo → overdraw ratios, Fmax logs and per-change deltas cannot be independently audited.
- Release cadence: core 1.6.3 (Dec 10) → SDK 0.5.81 (Dec 13) → ES2 draft 5 (Dec 16) → commit Dec 17. The competitor ships weekly; comparisons are a moving target.

---

## 7. Dash-GPU v0.8 (baseline for comparison)

Read from /workspace/Dash-GPU/README.md, CHANGELOG.md, evidence/v0.7/*, evidence/v0.8/*, git log (HEAD 8ec4ec1, 2026-12-18 09:02 +0400 "Merge PR #8 v0.8-clip"). Repo has **no CI config, no reference model, no licence**.

- **Target device:** ECP5 LFE5U-85F CABGA381 speed 6 (83,640 LUT4/FF, 208 DP16KD, 156 MULT18X18D, 365 I/O). **Simulation + Yosys/nextpnr only; no physical measurement** ("No physical FPGA measurements", route.txt).
- **Route (v0.7, dash_host = gpu + raster + 32-bit bus wrapper, 114 I/O):** 6,474 FF, 10,135 comb, **76/208 DP16KD (36 %)**, **71/156 MULT18X18D (45 %)**, 114/365 I/O (31 %). Placement 33.43 MHz → **post-route 35.65 MHz** (seed 1; before the SHADE split 26.10 MHz; critical path = fast-path combine color_r → shade → blend → w_color, ~28 ns). **v0.8 shader core + xform + clipper were added without a fresh map/route** (evidence/v0.8/shader.txt: "Not re-run for this increment: ECP5 map/route with the shader cores").
- **Measured cycle benchmark (240×160, Verilator 5.054, bench.cpp, evidence/v0.7/perf.txt):** rect (20,20)-(220,140): 24,000 covered px, 48,000 bounding-box candidates, 32×32 repeat texture, w=2, iw=128, fixed 4-tick memory response.
  - clear: 38,401 cycles (expect 38,400)
  - **untextured: 2.004 cyc/covered px** (= 1 candidate/clk; 35.65 M candidates/s peak; 17.8 M covered px/s on this 2× bbox-overdraw case)
  - nearest textured: 2.004 cyc/px
  - **bilinear: 12.155 cyc/covered px** (4 texel requests/px) → **2.93 M covered px/s**, **11.7 M texel reads/s** at 35.65 MHz
  - bilinear depth-failed over nearer quad: **2.74 cyc/px** → 13.0 M covered px/s
  - **1000 small 4×4 tris: 60.0 cycles/tri untextured (≈44 of which is pipeline drain between commands) → 594 k tris/s; bilinear 77.3 cyc/tri → 461 k tris/s**
  - bilinear depth overdraw without early Z: 10.18 cyc/px → 2.74 with v0.7 early depth.
- **Raster/fragment microarchitecture:** 1 candidate per clock (no quad traversal, no tiling, no 2×2 helper-pixel scheme); framebuffer RGB565 + 16-bit depth inferred on-chip (gpu.pixels, gpu.zbuf → 76 DP16KD); 16-stage interpolators; 24/8 dividers; a multi-cycle bilinear SHADE path that pauses scan-out (~8–10 clocks/px in v0.6; 11.17 → 12.16 in v0.7).
- **v0.8 additions (all in simulation, tests pass):** shader_core.sv (24-bit ISA: NOP/MOV/ADD/SUB/MUL/MAD/MIN/MAX/HALT; 64-entry program; 32×24-bit Q12.12 registers; uniforms u0..u3→R4..R7, u4..u19→R16..R31; inputs R0..R3; outputs R8..R12; **two instances**, vertex in xform.sv, fragment in gpu.sv; scalar 24-bit datapath, 1 instr/cycle, SIMD deferred); shader-driven vertex transform + hardware lighting; fragment shader runs *after* sampling with R0=light, R1..R3=RGB, R8..R10 out (no TEX in shader, no derivatives, no branches, no loops); 11-bit raster widened for 1280×720 (coords/edges/weights max 2047, area2 24-bit, interpolators 40-bit); test720 passes; **clip.sv**: near-plane clip (w ≥ 1/16) with rational attribute interpolation, perspective project, viewport rect clip, up to 12 triangles per input, **combinational * and /**; Rust assembler (tools/shader_asm.rs, 44-word demo); demo scene 10, 80 frames.
- **v0.8 verification:** make test (Verilator 5.054): 255 triangles / 1,266,954 accepted pixels; 65,536 read addresses, 38,400 post-reset pixels; depth order/ties/drain/far-plane/clear; 36 cube orientations; 153,600 crossing samples; texture nearest/bilinear/wrap/clamp/alpha/16-bit depth; 640×480 and 1280×720 suites; host bus; xform 16 random MVP triangles (max float error 0.50 px); shader tests (vertex equals fixed transform frame-for-frame, shader light equals modelled light, fragment pass/tint/invert, textured bilinear + fragment program = fixed path); clip test: trivial accept bit-identical; viewport clip 39 mismatches of 786 boundary px; near clip 82 of 710; fully-outside draws nothing. **No bit-exact reference model, no golden-scene hash gate in CI, no CI at all, no real-device run.**
- **Known open in v0.8:** SIMD execution; shader-compiler optimisation; clipper divider area/timing (combinational * and /); ECP5 map/route for the added cores; texture cache; burst memory interface; command queue; parallel raster/fragment units; overlapping bilinear phases (v0.7 still-open list); mipmapping, stencil, external framebuffer memory (v0.6 still-missing list).
- **Memory:** framebuffer + depth at 1280×720 = 2 × 1.8 MB → **needs external memory in hardware**; sim uses a fixed 4-tick texel memory model; no DDR/SDRAM controller, no real memory model.

---

## 8. Comparison table — Dash-GPU v0.8 vs Pinedra 1.6.3

| Dimension | **Dash-GPU v0.8** (ECP5 85F, sim + route) | **Pinedra 1.6.3** (Cyclone V SE, device-proven) | Gap |
|---|---|---|---|
| **Process** | Sim + Yosys map + nextpnr route (v0.7, not re-routed since v0.8); no physical run | Quartus full compile, 99 % full; runs on MiSTer; timedemos on real hardware | Pinedra proven end-to-end (core + driver + runtime + games) |
| **Architecture** | Immediate-mode scanline raster: 1 candidate/clk, bilinear multi-cycle stall; no tiles | **Tile-based deferred**: 32×32 tiles, bin heap, per-tile render, on-chip 16 KB tile buffer, write-out once | Pinedra has the right architecture for bandwidth |
| **Rasteriser** | 1 px/clk candidate (no quads), 11-bit coords, fixed-point weights | Pineda **2×2 quads**, 1/16 subpixel, fill rule, guard band ±8192, 4 px / 2 clk | 4× cycles/px plus helper-pixel machinery |
| **Clock** | **35.65 MHz** post-route (v0.7; v0.8 unknown — clipper has combinational divide) | **100 MHz design; 125 MHz shipped** (timing met) | **3.5× (125) / 2.8× (100)** |
| **Pixel rate (1 bilinear)** | **2.93 M covered px/s** (12.155 cyc/px) | **200 M/s @100 MHz; 250 M/s @125 MHz** | **68× / 85×** |
| **Pixel rate (untextured / nearest)** | 1 candidate/clk = 35.65 M/s (17.8 M covered px/s in bench) | 200–250 M px/s (2 px/clk) | **5.6×–11×** |
| **Pixel rate (2 stages / trilinear)** | Not supported | 100 / 125 M px/s | Feature plus 34× |
| **Cycles per covered px** | 2.004 untextured; **12.155 bilinear**; 2.74 depth-failed | **0.5** (1 quad / 2 clk); 1.0 with 2 stages/trilinear | **4× (unt) / 24× (bilinear)** in cycles |
| **Texel reads/s** | **11.7 M/s** (4 req/px, 4-tick fixed latency) | **800 M/s @100 MHz, 1,000 M/s @125** (8/clk, cached) | **68×–85×** |
| **Texture cache** | None (fixed 4-tick memory model) | 4-way, 64-B lines, parity-banked, non-blocking in-order, 64 KB across 2 copies, 117 M10K, 140.8 MHz | Pinedra's single biggest fill enabler |
| **Texturing** | 1 stage; RGB565 only; ≤256×256; nearest/bilinear; repeat/clamp; no mipmaps | **2 stages**; RGBA8888/RGB565/RGBA5551/RGBA4444/L8/A8/LA88/P8/FB; **≤2048²**; nearest/bilinear/**trilinear/all mipmap**; repeat/clamp/mirror | Feature gap: mipmaps, 2 stages, formats |
| **Triangle rate** | **594 k tris/s** untextured (60 cyc/tri incl. 44 drain), 461 k bilinear | **~0.8–1 M tris/s** setup, overlapped with rendering | 1.4–2.2× on tris (Dash's is small-tri pipeline-limited) |
| **Depth / stencil** | 16-bit Z, no stencil | **24-bit Z, 8-bit stencil**, full ops, polygon offset | Feature gap |
| **MSAA** | None | **2× MSAA**, alpha-to-coverage | Feature gap |
| **Blending** | 4-bit alpha blend | Full ES 1.1 factors + constant, ADD/SUB/REVSUB, logic ops, write masks | Feature gap |
| **Per-fragment** | Light modulation, 4-bit alpha; early depth (v0.7) | Fog, alpha test (8), scissor, early Z (per-sample/quad) | Feature gap |
| **Clears** | 38,400 cycles for 240×160 (≈1 clk/px) | Fast per-tile clears; full-window rect = clear; first clear free | — |
| **Shader / programmability** | **v0.8: scalar 24-bit Q12.12, 64-word, 32 regs, 8 ops, no TEX/derivatives/loops** (vertex + fragment) | GL core: **none (fixed function)**. **ES2 profile (built in RTL + model, draft 5): quad-SIMD f24, 1,024 instr, 256 uniforms, 4 state slots, TEX, dFdx/dFdy, DOT3, KILL, LOOP/BRK, no branches** | Dash ahead on GL-core shaders; Pinedra's ES2 machine is ~16× the program size and 4× the width |
| **Setup/transform** | v0.8 vertex shader (Q6.12/Q12.12, 4×18×18 mults, 24-clk shift-subtract divide) + clip.sv; host still supplies screen-space otherwise | IEEE **binary32** setup in hardware (FTZ, no FMA), 27-bit perspective divide, 120 clk/tri, culling, poly offset; host does transform/light/clip | Pinedra's setup is floating-point and part of a tiled pipeline |
| **Memory** | On-chip RGB565 FB + 16-bit Z (76 DP16KD); 1280×720 needs external; fixed 4-tick model | **DDR3 shared, no add-on SDRAM**; 128 MB bin heap; 168–184 MB texture heap; 4 FBs; 500 MB/s resolve + 500 MB/s scanout; 785 MB/s each way measured | Dash has no memory system yet |
| **Display** | None (frame dumps) | HDMI 640×480–1920×1080, analog 15 kHz (480i/240p), 25–100 Hz, four FBs | Feature gap |
| **Device logic** | 10,135 comb / 83,640 (12 %) + 6,474 FF; 76 DP16KD (36 %); 71 MULT (45 %) | 41,305 ALM / 41,910 (99 %); **553/553 M10K**; **112/112 DSP**; GPU 518 M10K + 87 DSP | Pinedra at the wall; Dash has **~5× logic headroom and 2.7× RAM headroom** on its device |
| **Clock headroom** | 35.65 MHz of a speed-6 ECP5 (≥100 MHz feasible with pipelining) | 125 MHz of Cyclone V (DSP 226 MHz, M10K 240 MHz limits) | Dash can close most of the clock with pipelining |
| **Verification** | Functional Verilator tests (255 tris, 1.27 M px etc.); frame hashes for v0.6 demos; no model, no CI, no golden gate | Bit-exact Python model (41 files), 23 test files, golden scene hashes, 43 Verilator benches bit-exact, CI on PR (28 + 12 benches), 3 long framework benches, trace replay, measured-device fps | **Pinedra's verification is 2–3 generations ahead** |
| **Docs** | README + CHANGELOG + evidence | Normative 167 KB SPEC + CORE + TIMING + FRAMEWORK + SDL2 + SPEC_ES2 + porters' guide (12 chapters) + CHANGELOG | Pinedra is a spec-quality project |
| **Licence** | **None** | GPL-3.0 core / LGPL-3.0 driver | — |

**Derived bottom line:** at current clocks Dash is **~68–85× behind in bilinear fill**, **~5.6–11× in untextured candidates**, **~1.4–2.2× in triangle rate**, and **3.5× in clock**. Decomposing the bilinear gap: 24.3× cycles/px × 3.5× clock = 85×. The cycles/px gap (12.155 vs 0.5) is ~4× raster/quad width, ~4–6× texture cache/request latency, ~2–3× the two-stage/trilinear mode. On logic/BRAM Dash has the headroom (12 % logic, 36 % BRAM used vs Pinedra at 99 %/100 %) — the gap is architecture, not chip capacity. On the **same ECP5-85F** Pinedra's whole design would *not* fit (it needs ~100 % of 85F logic, 1.5× its BRAM, 112 27×27 DSPs), so Dash cannot match Pinedra feature-for-feature on ECP5 85F — **the beat-Pinedra path is architectural efficiency (time·area), not a feature-list copy**.

---

## 9. Ten most important gap-closing actions (ordered by impact ÷ effort)

Estimates are my own engineering estimates at the current 35.65 MHz post-route clock unless noted; mark them unverified until measured with a bench like bench.cpp.

| # | Action | Why (Pinedra evidence) | Rough expected impact |
|---|---|---|---|
| **1** | **Texture cache + variable-latency memory response** — 16–64 KB, 4-way, 64-B lines, 4 parity banks, 2 copies; replace the fixed 4-tick per-texel response with a cached, in-order 8-tap/clk lookup (4-tap/clk first is fine) | Pinedra: 8 texel reads/clk, 1.1–1.8 lines/quad, 1–4 % miss; its bilinear filter is only 1,491 ALMs because the cache feeds it | **4–6×** on bilinear (removes the 4-request × 4-tick serialisation); prerequisite for #2 |
| **2** | **Pipelined bilinear filter at 1 px/clk** (three lerp8 per stage per channel in ALMs; 0 DSP; Pinedra's is 1,491 ALMs @152 MHz) and stop pausing scan-out | Pinedra: 24 lerp8/clk for 2 px/clk; 12.155 → ~1 cyc/px with #1 | **12.16 → 1–2 cyc/px = 6–12×** fill at the same clock |
| **3** | **Re-run ECP5 map/route now** (v0.8 clipper has combinational multiply/divide; shader cores added), then **pipeline the critical path (fast-path combine 28 ns) and the clipper divider** to push the clock from 35.65 to 100 MHz+ | Pinedra designed for 100 MHz from line one, ships 125 MHz; documented timing rules (DSP product → register, M10K 2-cycle read, register everything) | **2.8×** across all metrics at 100 MHz (and gives the real v0.8 baseline; currently unknown and suspect below 35.65 MHz) |
| **4** | **2×2 quad rasteriser (Pineda) with two pixel lanes (even/odd columns)** — 1 quad / 2 clocks = 2 px/clk; helper pixels; quad-aligned traversal | Pinedra: 0.5 cycles/covered px; 4 px / 2 clk; makes derivatives/LOD possible | **2.004 → 0.5 cyc/covered px = 4×**; with #1–#3 reaches ~100–200 M px/s at 100 MHz |
| **5** | **Tile-based binning (32×32 tiles) + on-chip tile buffer (16 KB double-buffered) + 2 px/clk write-out** | Pinedra: depth/stencil never in DRAM; write-out once; 24-bit Z + MSAA become cheap; 500 MB/s resolve; clears free; enables 2048² | Architectural enabler: removes depth DRAM traffic, enables MSAA/24-bit Z/stencil; prevents the memory-bandwidth wall that caps immediate-mode designs; biggest refactor (multi-week) |
| **6** | **Early depth rejection per quad/sample** (extend v0.7 per-pixel early depth: skip texture for any quad with no surviving sample; per-sample test) | Pinedra: 14–42 % of Quake II quads rejected; Q2 118 M → 70–100 M shaded px | **up to 1.7×** on front-to-back scenes; Dash already gets 10.18 → 2.74 cyc/px; quad-level adds ~1.3–1.6× more on Q2-like content |
| **7** | **Kill the per-command pipeline drain and add a command queue / frames-in-flight overlap** (44 of 60 cycles per small triangle is drain) | Pinedra: command ring; next frame binned while current renders (heavy Q2 frames 11.9–21.2 % shorter) | **~3.7×** small-triangle tris/s (60 → ~16 cyc/tri ⇒ 594 k → ~2.2 M at 35.65 MHz); at 100 MHz → ~6 M |
| **8** | **Hardware triangle setup in binary32 + guard band ±8192 + 1/16 px subpixel + 1/256 px vertex** (or fixed-point to the same spec) and move setup off the host | Pinedra: ~70 binary32 ops/tri, 1 tri / ≤120 clk ⇒ 0.8–1 M tris/s; ±8192 guard band removes host x/y clipping; exact integer edge functions | Removes the host/ARM bottleneck (Pinedra: 63/117 demos were CPU-bound on its predecessor); enables tiling; **~1 M tris/s setup** at 100 MHz; Dash's Q12.12 shader path is a stopgap |
| **9** | **Texture feature parity: two stages (time-multiplexed), mipmaps + LOD/trilinear, 2048² sizes, full format set (RGBA8888/RGB565/RGBA5551/RGBA4444/L8/A8/LA88/P8/FB-as-texture), repeat/clamp/mirror** | Pinedra measured 2.0–3.2 shaded px/screen px without mipmaps → mipmapping cuts effective overdraw toward 1×; lightmaps need 2 stages; P8/8-bit palettes are what the target games use | **~2× effective fill** from mipmaps; **feature parity** needed to run the same games (Quake II/III, Descent, Doom) — without it no benchmark is comparable |
| **10** | **Per-sample and raster feature parity + verification gate**: 24-bit Z, 8-bit stencil, 2× MSAA (alpha-to-coverage), alpha test (8), fog, TexEnv COMBINE/DOT3, logic ops, blend subtract/constant, polygon offset, cull, scissor, points/lines; **plus** a bit-exact reference model + golden-hash gate + per-block bit-exact benches + CI, and a real trace-replay measurement harness | Pinedra's CI (28 + 12 bit-exact benches + golden hashes + model tests) catches the bugs its spec-driven design creates; its fps claims rest on measured game traces, not estimates | Feature parity unlocks real-game benchmarks; verification gate protects the 1.0 claim; model + CI is ~2–3 weeks of work for a step-change in confidence |

**Also worth doing (beyond the 10):**
- **Pre-empt Pinedra's ES2 profile** with a **quad-SIMD, wider shader** (e.g. 256–1,024 instructions, TEX in shader, dFdx/dFdy, KILL/LOOP): Pinedra's ES2 machine (built in RTL + model) is 4-wide f24 with 1,024 instr / 256 uniforms and no branches; Dash's v0.8 is 64-word scalar Q12.12 — it will look dated by the time Pinedra ships ES2. (Dash's current scalar shader is *ahead* of Pinedra's GL core, which has none.)
- **Publish a licence** before v1.0 (Pinedra is GPL-3/LGPL-3 with a NOTICE; Dash has none → "all rights reserved" is a distribution blocker).
- **Measure on a real board** (any ECP5 dev board with SDRAM) — Pinedra's credibility comes from device-timed fps; Dash has "no physical FPGA measurements".
- **Memory controller**: 1280×720 (2 × 1.8 MB) and the texture heap need external SDRAM/DDR; Pinedra's 128 MB bin heap + 184 MB texture heap in shared DDR3 is the reference design.

---

## 10. One-paragraph executive summary

Pinedra is a **shipping, device-proven, tile-based deferred fixed-function GPU** on a Cyclone V SE (DE10-Nano/MiSTer) that fills **99 % of the chip** (41,305/41,910 ALMs, 553/553 M10K, 112/112 DSP), runs the GPU at **100 MHz (125 MHz build)**, and sustains a nominal **2 px/clk = 200 M px/s with one bilinear stage (250 M at 125 MHz), 100 M with two stages/trilinear, 800–1,000 M bilinear texel reads/s, and ~0.8–1 M tris/s setup** — with a **32×32 tile binner, Pineda 2×2 quad rasteriser (1/16 px), two pixel pipelines, a 4-way parity-banked texture cache (64 KB, 117 M10K, 140.8 MHz), 24-bit Z / 8-bit stencil / 2× MSAA, and 2 px/clk write-out**, verified by a **bit-exact Python model + golden scene hashes + 43 Verilator benches in CI**, GPL-3.0 core / LGPL-3.0 driver, and measured real-hardware timedemos (Quake II 123 fps @640×480, 64 @1024×768; Quake III 94/49; Doom 174.8/94.4; core 1.4.1, VSync off, ARM 1 GHz). Its weaknesses: 99 % full (no headroom), seed-dependent 125 MHz hardware (some boards fail), a spec whose bin-overflow spill path is not implemented, no shaders in the GL core (ES2 profile in draft/built-in-RTL), ARM-bound at 640×480, and missing measurement docs. **Dash-GPU v0.8** sits on an ECP5 85F at **35.65 MHz (v0.7 route; v0.8 un-routed), 2.93 M covered px/s bilinear (12.155 cyc/px), 1 candidate/clk untextured, 594 k tris/s, 76 DP16KD / 71 MULT / 10,135 comb** — i.e. **~68–85× behind in bilinear fill, ~5.6–11× in untextured rate, 3.5× in clock, but with ~5× logic and 2.7× BRAM headroom**. Beating Pinedra is an architecture + clock-closure programme (cache + pipelined bilinear filter + quad/two-lane raster + tiling + 100 MHz), not a feature-checklist copy — and on ECP5 85F a feature-identical clone of Pinedra is physically impossible (it needs ~1.5× the 85F's BRAM and ~100 % of its logic).

---

### Appendix A — Recovered pinedra.ai/specifications/ facts (search-index text, verbatim fragments)
- "Pinedra GPU draws two pixels per clock at 100 MHz, from triangles set up in hardware to a finished framebuffer in shared memory."
- At a glance table (reproduced in §1/§4): board, clock 100 MHz, feature class ES 1.1, TBR 32×32, pixel rate 2 px/clk 200 M / 100 M, texture rate 800 M texel/s, setup 0.8 M tris/s, 24-bit depth / 8-bit stencil, 2× MSAA + alpha-to-coverage, RGBA8888 ≤2048×2048, output ≤1920×1080, 1 GB DDR3 shared, ARM A9 dual 800 MHz (1000 option), API OpenGL 1.x 392/486 + ES 1.1, FPGA use core 1.6.2 41,305/41,910 ALMs (99 %), all 112 DSP, all 553 RAM blocks.
- "The core sets up each triangle, sorts it into the tiles it touches, and renders each tile completely on chip in **two pixel pipelines, the even and the odd columns side by side**, before writing it out once."
- Rendering-features table (reproduced in §3.1); "Nearest, bilinear, trilinear and all mipmap modes. Repeat, clamp-to-edge, mirrored repeat. Sizes up to 2048 × 2048. **A texture cache**".
- FPGA resources table: GPU (core_top) 518 M10K / 87 DSP; Framework 35 M10K / 25 DSP; total 553/553 and 112/112; "figures from Quartus Prime Lite 17.0.2, fitter seed 210"; "GPU itself accounts for about 85 % of the chip's ALMs".
- "The CI runs the model's tests and 28 Verilator benches on pull requests that change code, and three long whole-framework benches on the main branch."
- Performance section (fps table in §4.2) with footnote "Measured on the MiSTer with each game's built-in timedemo or demo, vertical sync off, ARM at 1000 MHz, core 1.4.1 (27 November)"; "At 640 × 480 most games are limited by the ARM, not the GPU."
- Licences table: pinedra-gpu core/spec/model/benches **GPL-3.0**; pinedra-driver **LGPL-3.0**.
- (pinedra.ai/ homepage): "A fixed-function 3D GPU built for MiSTer."; (/releases/): "It ships Pinedra GPU core 1.6.3 and driver 0.5.81."

### Appendix B — Local artefacts
- Clone: /workspace/swarm/pinedra/repos/pinedra-gpu (depth 1, commit 10e9016c9f4733a7824020805cfa285644b13b1f, 2026-12-17 11:00 +0100)
- This report: /workspace/swarm/pinedra/docs/competitor_pinedra.md
- Dash-GPU baseline read: /workspace/Dash-GPU/{README.md, CHANGELOG.md, evidence/v0.7/route.txt, evidence/v0.7/perf.txt, evidence/v0.8/*} at HEAD 8ec4ec1.
