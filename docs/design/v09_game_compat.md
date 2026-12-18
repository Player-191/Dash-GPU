# Dash-GPU v0.9 — Game compatibility: Quake / Quake II via captured command-stream replay

Status: design proposal for review (v0.9 planning). Baseline: Dash-GPU v0.8 ("core complete", README/CHANGELOG/evidence/v0.8). No v0.9 notes exist in the Dash-GPU repo yet (grep for v0.9/Quake/game found nothing).

Confidence tags used throughout: **[V]** = verified from the Dash RTL/evidence or a cited source during this design pass; **[A]** = assumption or estimate that M0 must confirm.

---

## 0. Executive summary

- **v0.9 deliverable** = frames of *real Quake 1 (and Quake II) scenes* captured from a GPL engine, replayed through the Dash RTL, and compared per-pixel with the GL reference. It is *not* interactive gameplay, not a port, and not a CPU-rendered preview.
- **Key finding 1 (driver-side T&L is fine and period-correct).** Dash v0.8's vertex-shader input formats are Q6.12 (18-bit, range ±32, LSB 1/4096) for both object vertices and the 4×4 matrix [V: xform.sv:12-14, 62-65]. World coordinates, camera-relative pivots and clip-space w (up to ~4096) cannot be represented. Quake-era 3D accelerators had **no** hardware T&L; the CPU transformed and lit vertices. The v0.9 driver therefore does model/view/projection, near+viewport clipping and per-vertex lighting in software (Rust), and submits screen-space triangles to the existing raster path (`xform_en=0`). The RTL does every pixel: rasterize, interpolate, texture, depth-test, blend, shade.
- **Key finding 2 (perspective UV needs a driver-side renormalisation).** The documented encoding `iw = round(255/w)` [V: README v0.6, gpu.sv:157-166] loses sub-texel precision beyond w≈100 and collapses (iw=0 → U=0) beyond w≈510. Quake's near/far is typically 4..4096 world units. The RTL arithmetic is scale-invariant: using `K = min(w₀,w₁,w₂)` per triangle with `iw_i = clamp(round(255·K/w_i),0,255)` and `uw_i = round(U_fix_i·iw_i/256)` restores full precision across the whole depth range. This is a driver rule, not an RTL change.
- **Key finding 3 (lightmaps).** GLQuake/Q2 always upload lightmaps as separate textures and combine base×lightmap either with SGIS/ARB multitexture or a two-pass modulate. The cheapest v0.9 route is **two-pass modulate** that reuses the existing `shade()` multiplier (`dst×src/255`) as a new blend operation, with depth writes disabled on pass 2 — no new samplers, interpolators or UV dividers. A second sampler (single-pass) is the v1.0 upgrade.
- **Hardware gaps that genuinely block a Quake frame (all small):** alpha-bearing texels + alpha test (sprites, masked textures); controlled depth write/test; a modulate blend op; texel addressing wider than 18 bits and separate log2u/log2v; a clear mask (GLQuake clears depth at frame start, colour only with r_clear [A: confirm in M0 census]). Everything else (command processor, indexed vertex buffers, mipmaps, palette LUT hardware, stencil, scissor) is analysed and scheduled for v1.0 or marked optional — none is needed to produce verified v0.9 captured frames.
- **Effort estimate:** ~9–11 person-weeks for M0–M6 (one driver engineer full-time, RTL pack A ~1–1.5 weeks of that; estimates are [A]). All of it is headless: no board, no display, no keyboard.
- **Data licensing:** engine code is GPLv2 (Quake 1999, Quake II 2001 [V]); id game data is proprietary and the shareware `pak0.pak` may only be redistributed as the complete unmodified archive with its licence [V, per SLICNSE.TXT §6 as quoted by a third-party README]. The repo therefore commits **no id data**: capture scripts + cvars + SHA-256 manifests go in the repo; streams and id-derived reference frames stay on the developer machine. Committed test evidence uses **LibreQuake** (free replacement assets, BSD-3-Clause per Debian copyright [V]) or synthetic streams.

---

## 1. Verified baseline: what Dash-GPU v0.8 can and cannot do

Facts below are read from the RTL (line numbers from /workspace/Dash-GPU @ current checkout).

| Area | v0.8 capability | Limit that matters for Quake | Evidence |
|---|---|---|---|
| Topology | One triangle per `start`; integer 11-bit screen vertices (0..2047); top-left rule; no lines/quads | Driver must fan/strip-expand every polygon | gpu.sv:13, 132-141; raster.sv |
| Vertex transform | Optional fixed 4×4 Q6.12 matrix or vertex shader; clip output Q20.12 (32-bit); 24-bit divide; screen 8.8 rounded, clamped 0..2047 | Q6.12 vertices and matrix are ±32 with 1/4096 LSB → world space and clip w up to 4096 do not fit; clip.sv only runs when `clip_en && xform_en` | xform.sv:12-14, 62-65; gpu.sv:305 |
| Clipping | clip.sv: homogeneous near-plane (w ≥ 1/16), perspective project, viewport rect clip; ≤12 tris; attributes rational-interpolated | Usable only with xform_en=1; screen-space path (xform_en=0) bypasses it → driver clips | clip.sv:18, clip_test.cpp; gpu.sv:305 |
| Interpolators | 5 × 16-bit (z, light, uw, vw, iw), 17-cycle latency; 2 × 24-bit/8-bit UV dividers | Adding a 2nd UV set costs 2 interp16 + 1 uvdiv | gpu.sv:157-166, 418-463 |
| Texture | Single external texel port `tex_req/tex_addr[17:0]/tex_ok/tex_rsp/tex_data[15:0]`, fixed 4-tick sim latency; RGB565 only; square POT 2..256 (`tex_log2` 1..8); repeat or clamp; nearest or bilinear | 18-bit texel address = 262,144 texels = 512 KiB; no alpha, no palette, no non-square, no mip access | gpu.sv:19-25, 41-44, 203-215; README v0.6 |
| Perspective UV | `uw`/`vw` 16-bit 8.8, `iw` 8-bit 255/w; U recovered by 2 dividers; texel coord is 8-bit → u range [0,256) texels | Precision collapses w≳100; zero beyond w≈510; u must fit 0..256 (BSP faces are <256 units [V: Quake Specs]) | gpu.sv:157-166; README v0.6 |
| Depth | 16-bit internal, clear 0xFFFF, test `pz <= old_z` always on, depth always written on pass | No depth-write off, no depth-test off, no clear mask | gpu.sv:230, 274-279, 291-296 |
| Blending | 4-bit constant alpha, `(src·a5+dst·(16-a5)+8)>>4`, alpha 15 = opaque; blend still writes depth | No per-texel alpha, no dst×src (modulate), no additive | gpu.sv:89-96, 231-246 |
| Shading | Fixed: `shade(c, light) = round(c·light/255)` per channel; optional fragment shader after filter/light; fragment runs only in slow path (fast path disabled when `fsh_en`) | Fragment shader inputs are raw 0..255 channels (c<<12): channel×channel products overflow Q12.12 → needs normalised inputs (see §3.4) | gpu.sv:74-79, 213, 250-267, 398-401 |
| Vertex shader | 64-word program, 32 × 24-bit Q12.12 regs; inputs R0..R3=(x,y,z,1), outputs R8..R11=clip, R12=light; u0..u19 → R4..R7/R16..R31 | Inputs are 18-bit Q6.12 sign-extended → ±32 local space only; no LUT, no branching, no divide | shader_core.sv:40-57; xform.sv:70-73 |
| Fragment ISA | NOP, MOV, ADD, SUB, MUL (>>>12), MAD, MIN, MAX, HALT; 64 words; 6-bit entry; R13..R15 are free | No shifts, no comparisons, no texture sample in shader (sampling is fixed-function before the shader) | shader_core.sv:4-7, 28-39; gpu.sv:35-37 |
| Framebuffer | Internal RGB565 + depth, W×H parameters; 240×160 = 75 KiB each; 1280×720 = 1.8 MB each (needs external memory) | 240×160 fits on-chip; 1280×720 does not | gpu.sv:49-56; README |
| Host bus | dash_host 32-bit register bus, 7-bit address; push start, poll busy/done; shader RAM (0x70/0x74) and uniform (0x78/0x7C) write ports | Free register slots: 0x0C–0x0F, 0x4C–0x4F, 0x6C–0x6F | host.sv:88-148 |

**What v0.8 can already do for Quake (no RTL change):** untextured/filled and single RGB565 textured triangles with nearest or bilinear filtering, repeat/clamp, interpolated depth + 8-bit per-vertex light, 4-bit constant-alpha blends, driver-side T&L/clip, textures up to 256×256, up to 512 KiB of texture data. That is enough for an opaque world frame whose lightmap is **baked** into per-surface textures, and for the M1 pipeline prove-out.

---

## 2. What Quake 1 and Quake II actually need

### 2.1 Quake 1 (GLQuake, id Tech 1/2)

- **World**: BSP surfaces (convex polygons with 3..N edges) drawn with the surface's base texture and a **separate 8-bit lightmap** (16 world units per luxel; up to 4 light styles per surface; lightmaps are packed into 128×128 atlas textures, up to 64 atlas blocks; lightmap formats GL_LUMINANCE/GL_RGBA etc.) [V: Quake specs & Android gl_rsurf.cpp excerpt; GLQuake}.
- **Texel density**: at default scale 1 texel = 1 world unit [V: Quake Editing Primer]. The BSP compiler guarantees each face's extents are **< 256 units** [V: Quake Specs v3.4], so a face's UV span fits Dash's 8.8 texel range (0..256) — except scaled-texture faces, which the driver must split.
- **World lighting combine**: GLQuake uses SGIS multitexture when available (two texture units combined in one pass) and otherwise a two-pass combine (lightmap pass with a modulate-style blend, sorted by texture) [V: Q2DP Rendering Library notes SGIS multitexture for GLQuake; two-pass form is from source knowledge [A] to re-verify in M0 by census].
- **Alias models (MDL)**: 8-bit palettized skins, triangle strips, per-vertex lighting from a normal-index lookup table, applied via `glColor3f(l,l,l)` with GL_MODULATE for the model pass and GL_REPLACE afterwards [V: gl_rmain.c fetch]. Vertex transform is CPU-side in GLQuake (no hardware T&L in 1997).
- **Sprites**: textured quads/triangles with **alpha test** (`glEnable(GL_ALPHA_TEST)` around the sprite; threshold ~0.666 [A: value from GLQuake R_Init, re-verify]) [V: existence of alpha-test path].
- **Water/lava/teleport**: surfaces flagged turbulent are **subdivided at 64-unit boundaries** and drawn as GL_POLYGONs with per-vertex UV perturbation from `turbsin[]` each frame [V: gl_warp.c fetch]. Translucency uses constant alpha (`r_wateralpha`, typical 0.33/0.5) with blending and depth-write off [A: exact depth-mask call from source knowledge]. The warp is per-vertex, so the captured stream already contains the perturbed UVs — **no GPU turbulence feature is needed**.
- **Sky**: a 256×128 sky texture split into a 128×128 opaque layer and a 128×128 alpha layer; both drawn as scrolled GL_POLYGONs; the second layer uses GL_BLEND [V: gl_warp.c fetch].
- **Strengths exploited**: no stencil (Q1 never uses it); depth is 16-bit GL (matches Dash); no mipmap requirement if the reference is configured without mipmaps; no scissor needed for 3D; no vertex arrays needed (both GLQuake and Q2 GL are immediate-mode `glBegin/glEnd` [V: gl_rmain.c uses GL_QUADS/GL_TRIANGLE_STRIP/GL_TRIANGLE_FAN; gl_warp.c uses GL_POLYGON]).

### 2.2 Quake II differences (v0.9.1 milestone)

Quake II (id Tech 2, GL renderer in `ref_gl`) adds, relative to Q1: **coloured 8-bit lightmaps** (RGB, same 128×128 block scheme), **multitexture** (base+lightmap, ARB multitexture when present) [V: Q2DP reference lists GL_EnableMultitexture/GL_MBinder and multitexture], **skybox** (6 × 256×256 faces), **32-bit RGBA textures** (PCX/TGA pics, HUD), **SURF_TRANS33 / SURF_TRANS66** constant-alpha surfaces, alpha-tested sprites/decals, translucent models (RF_TRANSLUCENT, depth-write off), and **coloured per-vertex model lighting** (glColor3f with RGB) [A: from engine knowledge; confirm by census]. Coloured vertex light is the one Q2 item without a clean Dash mapping in v0.9: approximate as grayscale (8-bit light path) or add per-vertex RGB interpolators later.

### 2.3 GL call inventory that a capture must cover

Verified as used by GLQuake: `glBegin/glEnd`, `glVertex3f/3fv`, `glTexCoord2f/2fv`, `glColor3f/4f/4fv`, primitive modes QUADS / TRIANGLES / TRIANGLE_STRIP / TRIANGLE_FAN / POLYGON; `glEnable/glDisable` of TEXTURE_2D, DEPTH_TEST, BLEND, ALPHA_TEST, CULL_FACE; `glTexEnv` MODULATE/REPLACE; `glTexImage2D` (GL_RGBA/GL_RGB/GL_LUMINANCE, unsigned byte); `glTexParameter` filters; `glBindTexture`; `glBlendFunc`; `glDepthMask`; `glClear`; `glLoadMatrixf` (or equivalent matrix setup); `glViewport`; `glReadPixels` (envmap, not needed for replay); multitexture via SGIS/ARB unit select + multitexcoords [V for the bolded items from fetched gl_rmain/gl_warp/gl_rmisc excerpts; remainder from source knowledge [A] — the M0 census will produce the definitive list from real streams].
Quake II additionally calls the multitexture entry points and uses unit-1 texture coordinates. Any GL call outside the recorded allowlist must **abort the capture** (no silent dropping) — see §5.

### 2.4 Licensing and data

- **Engine code**: Quake 1 source (WinQuake, GLQuake, QuakeWorld) released under GPL-2.0-or-later on 1999-12-21; repo `id-Software/Quake`. Quake II source released GPL on 2001-12-22; repo `id-Software/Quake-2`. Modern SDL2 ports (FitzQuake/QuakeSpasm/Yamagi Quake II) are GPL derivatives and are the practical capture builds [V: Wikipedia; id-Software GitHub repos].
- **Engine patches** (adding a 240×160 video mode, capture hooks) are GPLv2 and must be published with the capture scripts.
- **id game data**: proprietary. Free redistribution covers only the complete, unmodified shareware archive with its licence file (SLICNSE.TXT §6) [V: third-party README quoting the licence]. So: never commit `pak0.pak`, streams, or frames that embed id textures. Local runs use a user-supplied shareware `pak0.pak` (and Quake II shareware `pak0.pak`, same id shareware model [A]).
- **Committed evidence**: **LibreQuake** (free replacement game data; BSD-3-Clause per Debian copyright, some files CC0) [V]. It has no original Quake demo files, so the capture build uses scripted camera/console commands (`+map`, fixed `host_framerate`) or a map made for LibreQuake instead of `playdemo`.
- Share registers/derived frames: keep in `capture/out/` (git-ignored); commit only SHA-256 manifests + metadata so results are reproducible without redistributing data.

---

## 3. Gap analysis: the minimal v0.9 feature set

### 3.1 Feature matrix

Legend: **v0.9-min** = required for the first verified captured Quake/Q2 frames; **v0.9-opt** = cheap, include if time allows; **v1.0** = real-time/architecture, not needed for captured-frame correctness. "Driver" means no RTL change — the Rust driver emulates it.

| # | Feature | Q1 | Q2 | Dash v0.8 | Disposition | Where / RTL delta |
|---|---|---|---|---|---|---|
| 1 | Textured triangles, nearest/bilinear, wrap/clamp | ✔ | ✔ | ✔ | **have** | — |
| 2 | Palettized 8-bit textures | ✔ | ✔ | ✘ | v0.9-min, **driver** | Driver expands 8-bit + palette → RGB565/RGBA4444 at upload. No palette hardware in v0.9. |
| 3 | Texel alpha + alpha test | sprites, masked, sky alpha | sprites, decals, masked | ✘ | **v0.9-min RTL** | Add texel format (565 / 4444), filtered 4-bit alpha, `alpha_test_en` + 4-bit threshold, discard before depth write. |
| 4 | Lightmap = 2nd texture | ✔ | ✔ (coloured) | ✘ | **v0.9-min RTL (small)** | Primary: two-pass modulate op (§3.3) + depth-write off. v1.0: 2nd sampler. |
| 5 | Non-square POT textures | 64×128, 128×64, 256×128 sky | some | ✘ (single `tex_log2`) | **v0.9-min RTL (tiny)** | Split into `tex_log2u[3:0]` + `tex_log2v[3:0]`; two wrap masks and two address shifts. |
| 6 | Texture working set > 512 KiB | ✔ | ✔ | ✘ (18-bit texel addr) | **v0.9-min RTL (tiny)** | `tex_addr/tex_base` 18 → 24 bits (32 MiB texel space); sim model = flat array; hardware VRAM is v1.0. |
| 7 | Depth write control | water, mirror, sprites | translucent models | ✘ | **v0.9-min RTL (tiny)** | `depth_wr`: test still decides visibility, pass skips depth write. |
| 8 | Depth test enable | polyblend, 2D overlays | HUD/pics | ✘ (always on) | **v0.9-min RTL (tiny)** | `depth_test_en` bit: skip compare (and depth write) for overlays. |
| 9 | Blend op select | alpha, modulate (lightmap) | alpha, modulate | alpha only | **v0.9-min RTL (tiny)** | `blend_op[1:0]`: 0 = alpha (existing), 1 = modulate `round(dst·src/255)` (reuse `shade()`), 2 = additive (optional Q2/particles). |
| 10 | Clear mask | depth-only frame clear | depth clear | clear = colour+depth | **v0.9-min RTL (tiny)** | `clear_mask[1:0]` (colour, depth) in CTRL or the new state register. |
| 11 | 4-bit constant alpha | water 0.33/0.5, polyblend | TRANS33/66 | ✔ | **have** (limitation: 4-bit quantisation, ±1/32 error; 1/3→5/16, 2/3→10/15) | — |
| 12 | Per-texel alpha **blend** | alpha sky layer | RGBA models/sprites | ✘ | v0.9-opt / v1.0 | Alpha test gives a hard cutout for sky; per-texel blending needs 565α expansion + blend input mux. |
| 13 | Per-vertex colour (RGB) | grayscale only | coloured models | grayscale light only | v1.0 | +3 interp16 for RGB, or fragment uniforms for constant colour (already possible). |
| 14 | Scissor rectangle | no | no | ✘ | v1.0 (not needed for 3D) | Cheap ("AND mask on write address"), needed only for HUD/console clipping. |
| 15 | Mipmaps | default on, configurable | configurable | ✘ | **not needed** for v0.9 | Reference captures run with `gl_texturemode GL_NEAREST` or `GL_LINEAR` (no mips). Real mip LOD needs derivatives → v1.0. |
| 16 | Stencil | never | never | ✘ | **not needed** | Q3 feature only. |
| 17 | Indexed triangles / vertex+index buffers | strips/arrays in source | strips/arrays | ✘ | v1.0 architecture | Driver expands to independent triangles for v0.9 (correct, ~3× vertex data). Needed for real-time throughput, not correctness. |
| 18 | Command processor / command FIFO | — | — | per-triangle start/done handshake | v1.0 architecture; **not blocking v0.9** | Host handshake is ~10 register writes + poll per triangle (~4% of frame cycles at 240×160, see §6 perf note); needed for hardware throughput and streaming. |
| 19 | Texture upload path | — | — | none (driver writes the memory model) | v0.9 sim: driver writes model memory; hardware DMA is v1.0 | API-level `TEX_UPLOAD` record; hardware: streaming write port. |
| 20 | Hardware vertex clip usable from driver transform | — | — | clip.sv only with xform_en | v0.9-opt | Add a "clip-space input" bypass (feed xc,yc,wc directly) to reuse clip.sv and validate it on real data; otherwise driver clips. |
| 21 | RGB332 / palette LUT in hardware | VRAM saving only | — | ✘ | v1.0 | Driver expansion is simpler and loss-free; a palette LUT would save 2× texture memory. |
| 22 | Coloured debug/dumps | — | — | read_pixel | ✔ | Frame readback via `read_pixel` → RGB565/PPM. |

### 3.2 RTL "pack A" — exact small changes (v0.9.0)

All are local to the fragment/write stage and host wrapper; none touches the bit-exact textured arithmetic for existing modes. Names are proposals.

1. **A1 Texture format + alpha test.** Add `tex_fmt[1:0]` (0 = RGB565, 1 = RGBA4444). For RGBA4444: R,G,B 4→8 bits by bit replication; alpha nibble is filtered with the same nearest/bilinear selection (bilinear expands the existing 4-channel bilerp: three 8-bit RGB bilerps + one 4-bit alpha bilerp) and compared against `alpha_thresh[3:0]` (GL_GREATER semantics: pass if `alpha > thresh`). Failing fragments are discarded before the depth test and before any write (and skip the fragment shader). Fast path: nearest+RGBA4444 requires the same 1-request-per-pixel structure, so alpha test can stay in the fast path; bilinear alpha test stays in the slow path. Add alpha path to the existing fast-path slot alignment (texel response already aligned at slot 1).
2. **A2 State register (0x0C).** `[1:0] tex_fmt; [5:2] tex_log2v; [6] depth_test_en; [7] depth_wr; [9:8] blend_op (0 alpha, 1 modulate, 2 add); [10] alpha_test_en; [14:11] alpha_thresh; [15] tex2_en (reserved for v1.0); [17:16] clear_mask` (used with CTRL clear). All reset to v0.8-compatible defaults (565, log2v = log2u when unused, depth_test_en=1, depth_wr=1, blend_op=0, alpha_test_en=0, clear_mask=3).
3. **A3 Modulate blend.** In the write stage, `blend_op==1`: `out_c = shade(dst_c, src_c)` per channel (identical round-to-nearest c·i/255 as existing light modulation, reusing the same multiplier structure), ignoring alpha; depth write suppressed when `depth_wr=0`. `blend_op==2`: `out_c = min(255, dst_c + src_c)`.
4. **A4 Depth test / write control.** `depth_test_en=0` → always pass; `depth_wr=0` → pass but leave `zbuf` unchanged. The existing single read/write port structure is unchanged; the write enable simply gates the zbuf write (keep `pixels` and `zbuf` single-read/single-write to preserve DP16KD inference — AGENTS.md invariant).
5. **A5 Addressing.** `tex_addr/tex_base` 24 bits; replace single `tex_log2_r` with `tex_log2u_r`/`tex_log2v_r`; wrap masks per axis (wrap: `u[7:0] & (sizeu-1)`, `v[7:0] & (sizev-1)`; clamp: clamp to size-1); address = `tex_base + (v << log2u) + u`. Rounding/clamp behaviour for existing 565 square draws must reproduce v0.8 hashes exactly (log2v = log2u).
6. **A6 Clear mask.** `clear` honours `clear_mask[0]` (colour ← fill, existing) and `clear_mask[1]` (depth ← 0xFFFF). Existing behaviour with mask=3.
7. **(optional) A7 Alpha test source selection.** GL tests *filtered* alpha; if area pressure matters, test the nearest texel's alpha instead and document the difference (only affects bilinear edges of sprites).

**Verification for pack A**: each change gets a bit-exact extension of the C++/RTL reference model in the style of `texture.inc` (new tests for RGBA4444 + alpha test, modulate, depth mask, depth-test off, non-square wrap/clamp, 24-bit base, clear mask), and the full v0.8 suite hashes must be unchanged before merge. Pack A ≈ 350–600 lines of RTL + tests [A: estimate].

### 3.3 Lightmap combine: decision

| Criterion | Option A: two-pass modulate (recommended v0.9) | Option B: second sampler (v1.0) |
|---|---|---|
| RTL cost | blend_op=MODULATE (reuse `shade()`) + `depth_wr`; no new interpolators | +2 interp16 (uw2, vw2), +1 uvdiv, 2nd tex base/log2u/log2v/wrap, texel-port arbitration (2 sequential requests/pixel), fragment inputs R13..R15 |
| Per-pixel cost | 2 draws of the same geometry; each pass stays on the existing fast (nearest) or slow (bilinear) path | one draw but every pixel is multi-cycle (2+ texel fetches; 8 fetches if bilinear) |
| Fast path | preserved (pass 1 and pass 2 both single-texel draws) | lost for lightmapped draws |
| Correctness | matches GLQuake's own non-multitexture path and Q2's fallback path; depth test LEQUAL on pass 2 with depth-write off reproduces the two-pass result | single-pass, exact GL multitexture semantics |
| Driver work | emit two draws per lit surface (pass 2 depth func LEQUAL, `depth_wr=0`) | one draw, two UV sets; map Q2 unit-1 texcoords directly |
| Risk | world overdraw ×2 (≈2× world pixel cost, fine for 240×160) | texel port/bandwidth and scalar-pipeline latency: could be 10–20× slower per pixel |

**Decision: Option A for v0.9** (cheapest correct path, matches the engine's own reference fallback); Option B specified for v1.0 when the fragment pipeline is widened. Note that the two options produce *different* depth-test edge behaviour at exactly-equal depth; the comparison harness tolerates this as a known difference (§7).

Draft two-pass emission for one lit surface (driver):

1. Pass 1: base texture, `tex_en=1`, light from vertex lighting (GL `glColor3f` → Dash 8-bit light; 255 for unlit world), normal alpha/blend state, depth test LEQUAL, `depth_wr=1`.
2. Pass 2: lightmap texture (128×128 atlas region; UV2 as the lightmap UVs), `blend_op=MODULATE`, `depth_test_en=1`, `depth_wr=0`, light = 255, alpha test off. Destination is the pass-1 colour (just written by the same surface or by a nearer surface); modulate yields `base × lightmap`.

### 3.4 Mapping onto the fragment shader stage

Two ways to express a Quake world fragment on the v0.8 fragment core:

**(a) Fixed path (two-pass).** No shader. Pass 1 uses `shade(texel, light)`; pass 2 uses the new modulate blend, which is the same `shade()` multiplier applied to (destination, source). This is the recommended v0.9 path and costs one mux in the write stage.

**(b) Programmable fragment program (for the v1.0 second sampler, or for per-draw effects such as Q2 overbright/tint).** The fragment core should get a normalised-input mode, because the v0.8 wiring feeds raw channels (`c<<12` = value c ∈ 0..255) and a channel×channel product overflows the 24-bit Q12.12 register (255·255·4096 > 2²³). With a new `fsh_norm` bit (CTRL bit 30 is free), the fragment core loads `round(c·4096/255) ≈ (c<<4)+(c>>4)` into R0..R3 and, for a second sampler, R13..R15 (three free registers; add `in4..in6` to shader_core and load them into regs[13..15] on `start`). Uniform u0 = 255 (Q12.12 raw 1,044,480, fits). The program (10 of 64 words, one entry):

```
; Quake world fragment: r0 = vertex light, r1..r3 = base texel RGB,
; r13..r15 = lightmap RGB, all normalised to [0,1] in Q12.12; u0 = 255.0
mul r8, r1, r13      ; base * lightmap
mul r9, r2, r14
mul r10, r3, r15
mul r8, r8, r0       ; * vertex light
mul r9, r9, r0
mul r10, r10, r0
mul r8, r8, u0       ; rescale 0..1 -> 0..255  (bits 19:12 are the channel)
mul r9, r9, u0
mul r10, r10, u0
halt
```

Correctness of the value chain (Q12.12): inputs ≤ 4096; each `mul` gives `(a·b)>>12` ≤ 4096; final product 4096·1,044,480 = 4.27e9 fits the 48-bit product, shifted result 1,044,480 < 2²³; output bits 19:12 = channel. Rounding: each MUL truncates (≤1 LSB error per multiply); acceptable for v0.9 and measurable in the compare harness. Alternative simpler program when lightmaps are baked or a fixed lightmap multiply is added: `mul r8, r1, u1` with u1 = precomputed per-draw intensity/tint.

**Vertex shader:** not used for Quake in v0.9. Reasons (verified): xform inputs and matrix are Q6.12 = ±32 with 1/4096 LSB [V: xform.sv]; a camera-relative world transform needs a scale of 1/16..1/128 to fit ±4096 world coordinates, which pushes matrix entries past ±32; even if matrices were widened, the vertex program has no lookup (Q1 alias lighting is a 256-entry normal-index table) and no branch. It *can* be used for local-space alias models positioned within ~350 units of the camera (camera-relative coords scaled by 1/16, matrix = P·R/16 — entries ≤ ±32; vertex LSB = 0.0039 world units ≈ 0.02 px at 30 units), and that is a reasonable v0.9-opt demo of the v0.8 vertex core. Real use needs wider vertex/matrix formats (24-bit Q12.12 or 32-bit floats) → v1.0.

### 3.5 Numeric rules the driver must implement (all verified against RTL arithmetic)

1. **Perspective UV renormalisation (mandatory).** Per triangle: `K = min(w0,w1,w2)` (clip-space w > 0 after clipping; w = distance along view axis). `iw_i = clamp(round(255·K/w_i), 0, 255)`; `U_fix_i = round(u_texels_i·256) mod 65536`; `uw_i = (U_fix_i·iw_i + 128) >> 8`; same for V. This reproduces `U = (Σw·uw)/(Σw·iw)` correctly; the near vertex gets iw=255 (≈1/255 texel granularity) and distant vertices get proportionally tiny weight. The literal `255/w` convention fails for w > ~100 and returns U=0 for w ≳ 510.
2. **UV range.** u, v in texels must lie in [0,256); wrap-mode textures: take the value modulo 256 (arbitrary per-vertex offset is harmless because interpolation is over the true un-modded value; the hardware masks by the texture size, a power of two dividing 256). Clamp-mode textures: clamp in the driver before encoding. Any triangle whose per-vertex u or v range exceeds 255 texels (only scaled-texture BSP faces) must be split by the driver. BSP faces < 256 units and 1 texel/unit [V] make this rare. Lightmap UVs (atlas ≤ 128×128) are always in range.
3. **Screen coordinates.** Integer 11-bit vertices; driver computes `x_s = round((ndc_x·0.5+0.5)·W)`, `y_s = round((1 − (ndc_y·0.5+0.5))·H)`. No subpixel positions → silhouette/edge tolerance of ±0.5–1 px. (Subpixel vertices = v1.0 raster widening.)
4. **Clipping.** Driver Sutherland–Hodgman: near plane `z_clip ≥ −w` (w > ε), then guard-band/viewport clip to [−G, W+G]×[−G, H+G] with G = 16 px so coordinates fit 0..2047 and edge slopes stay accurate; attributes (u,v, light, colour, depth) interpolated linearly in clip space. (Optional v0.9-opt: feed clip-space coords to clip.sv instead.)
5. **Depth.** `z_win = clamp(ndc_z·0.5 + 0.5, 0, 1)`; apply GL depth range `[zmin,zmax]` (GLQuake/Q2 use the depth-range hack for the viewmodel — implemented entirely here); quantise `d16 = round(z_win·65535)`. GL_LEQUAL ↔ Dash `pz <= old_z`; clear = 0xFFFF.
6. **Culling.** GL `gl_cull` state recorded per draw; if enabled, driver drops back-facing triangles by screen-space signed area (GLQuake default is culling off [A]). No RTL change.
7. **Colour/light quantisation.** GL `glColor3f` → 8-bit light (luma = max or GL red channel; GLQuake passes grey). Constant colour via GL `glColor4f` → untextured colour path + 4-bit alpha.
8. **Index expansion.** GL_TRIANGLE_STRIP/FAN/TRIANGLES/QUADS/POLYGON → independent triangles (fan triangulation for convex polygons). Vertex shader/lighting computed per source vertex before expansion.
9. **Texture upload conversion.** 8-bit palettized → palette lookup → RGB565 (opaque) or RGBA4444 (textures flagged alpha: Q1 sprites, Q2 sprites/pics; Q1 palette index 255 = transparent → alpha 0). 32-bit RGBA → RGBA4444 (or 565 if alpha is all 255). Lightmaps: GL_LUMINANCE 8-bit → RGB565 grey; GL_RGB → RGB565; GL_RGBA → RGB565 of RGB. Texture dimensions: next/actual power of two as uploaded (GLQuake uploads POT), two log2 values. No mip levels stored (base level only).

### 3.6 Host API: proposed v0.9.0 register-map extension

No new top-level pins: the 7-bit × 32-bit bus in dash_host gains one 32-bit state register plus widened existing fields. Hardware DMA for texture upload is explicitly a v1.0 item; in v0.9 simulation the driver writes the testbench texture memory model directly through the bridge.

| Addr | Register | v0.9 content |
|---|---|---|
| 0x00 | CTRL | unchanged bits 0..29; **bit 30 = `fsh_norm`**; bit 31 = reserved |
| 0x08 | TEXBASE | `tex_base[23:0]` (was [17:0]; upper bits were zero) |
| 0x0C | STATE2 (new) | `[1:0] tex_fmt; [5:2] tex_log2v; [6] depth_test_en; [7] depth_wr; [9:8] blend_op; [10] alpha_test_en; [14:11] alpha_thresh; [17:16] clear_mask; [31:18] reserved` |

v1.0 sketch (documented now so the stream/API does not box us in): a 32-bit command FIFO with opcodes `SET_STATE, TEX_UPLOAD, DRAW_INDEXED(mode, count, base), CLEAR, FENCE` and vertex/index buffers in shared memory; vertex record = {x,y,invw-or-iw, z, light, u,v, u2,v2, color} in a packed fixed-point format (see Appendix C).

---

## 4. Software driver design (Rust, no crates — matches tools/shader_asm.rs convention)

### 4.1 Layout (all under /workspace/swarm/gamecompat/)

```
docs/v09_game_compat.md      this document
capture/                     C shim + engine build scripts (GPLv2 patch), cvar configs
  shim/glcap.c               GL/GLX interposer (capture) and stream writer
  configs/quake1_golden.cfg  cvars + demo/map script for golden captures
  out/                       streams, reference PNG/PPM, logs  (git-ignored: id data)
  MANIFESTS/                 sha256 of streams, paks, engine commit, reference frames
driver/                      Rust: stream parser, GL→Dash translator, compare tools
  src/stream.rs  src/glstate.rs  src/transform.rs  src/clip.rs  src/tex.rs
  src/lightmap.rs  src/dash.rs  src/simffi.rs  src/compare.rs  src/main.rs
sim/                         C++ Verilator bridge (pattern: Dash-GPU/rust/bridge.cpp)
  bridge.cpp  Makefile       compiles Dash RTL read-only + a v0.9 wrapper owned by the RTL track
tests/                       bit-exact vectors, unit tests, synthetic streams (no id data)
evidence/                    small committed results: hashes, contact sheets (LibreQuake), logs
```

### 4.2 Pipeline

```
GL engine (GLQuake/FitzQuake/Yamagi Q2, patched 240×160 mode)
   │  calls GL + GLX (Xvfb + Mesa llvmpipe, software)
   ▼
glcap.so interposer  ──►  stream file (resolved draw batches + texture ops + state table)
   │
   ├──────────────► (optional) Mesa "replay-to-GL" tool: stream → real GL frames  = reference check
   ▼
dashreplay (Rust)
   stream.rs   parse, validate magic/version, build per-frame draw lists
   glstate.rs  state dedup (matrices, enables, blend, tex bindings, alpha func)
   transform.rs per-vertex f64 MVP → clip; cull; lighting → 8-bit light
   clip.rs     near-plane + guard-band clip; attribute interpolation
   tex.rs      paletted/RGBA → RGB565/RGBA4444; dims → log2u/log2v; bump allocator, 32 MiB
   lightmap.rs 128×128 atlas bookkeeping; per-surface UV2; pass-2 draw emission (modulate)
   dash.rs     per-triangle command encode against the 0x00..0x7C register map
   simffi.rs   FFI to sim/bridge.cpp → Verilator model (single-threaded, like rust/driver.rs)
   compare.rs  RGB565 readback vs quantised reference; metrics; HTML/PPM/PNG outputs
```

- **Threading/FFI**: same pattern as `Dash-GPU/rust/{driver.rs,bridge.cpp}` — the bridge owns one Verilated model, the Rust driver drives it serially (reset, register writes, start pulse, poll `done`/`busy` with a timeout, readback loop over `read_x/read_y`). Buffers are copied immediately by the bridge; no pointers retained. (Single-threaded because the Verilator model is not thread-safe; parallel speed-up comes from running independent frames as separate processes like `make demo7`.)
- **Memory model**: sim bridge exposes the external texture memory as a flat `Vec<u16>` of 2²⁴ entries (32 MiB) driven by the same 4-tick response model as the v0.8 testbench; driver writes texels then issues draws. If a v0.9 RTL adds a real upload port, only `dash.rs`/`simffi.rs` change.
- **Command granularity**: v0.9 emits one triangle per GPU command via the existing register bus (no FIFO). Vertex attributes are recomputed per triangle (no index cache), costing CPU time only. A captured 240×160 frame of ~1–3k triangles issues ~30–100k register writes: negligible next to the Verilator simulation time.
- **Determinism**: f64 transforms from the stream's f32 inputs; fixed rounding rules (§3.5); no randomness, no time, no threads inside a frame. Two runs on the same stream produce byte-identical RGB565 frames (hash-compared in CI).
- **Honesty guard**: the only source of Dash frames is `read_pixel` after RTL rendering. The driver never synthesises pixels. Each frame writes a manifest: draw count, triangle count after clip, texel-request count (from the memory model), vertex-shader/fragment-shader usage counts, processed colour-modulate (pass-2) count, RTL cycle count, per-metric diff vs reference. A frame with zero triangle draws or zero RTL cycles fails validation.

### 4.3 CLI tools

- `dashreplay --stream F --frame N --out f.rgb565 --ref ref.png --manifest m.json` — one frame through RTL sim.
- `glref --stream F --frame N --out ref.png` — optional: replay the stream to real GL (Mesa) to prove the stream is complete (compare against the live engine screenshot from capture time).
- `dashdiff a.rgb565 b.png` — quantise the reference to RGB565 (round-to-nearest in 5/6/5), compute per-pixel metrics, write a diff heat map and JSON.
- `dashcensus --stream F` — opcode/state feature census (feeds the M0 allowlist and the RTL priority list).

---

## 5. Capture / replay plan

### 5.1 Capture host (one-time developer/CI job, headless)

- **Engines**: Quake 1 — a GPLv2 capture build. Preferred: **QuakeSpasm or FitzQuake** (SDL2, builds on modern Linux, still immediate-mode GL for the world); fallback: original GLQuake source (X11/GLX) if its GL call set is closer to the 1997 baseline. Quake II — **Yamagi Quake II** (SDL2, GPLv2) or id-Software/Quake-2 LINUX build. Record the exact commit and patches in the manifest.
- **Display**: **Xvfb + Mesa llvmpipe** (software GL 1.4+, no GPU). A local patch adds a 240×160 video mode (or forces vid width/height) so the reference is native 240×160, matching Dash's product resolution; capture in a 24-bit X visual / RGBA readback to avoid 16-bit GL dithering (quantise once in `dashdiff`). Optionally also capture 320×200 and 1280×720 for the wide target later.
- **Audio/input**: `-nosound`, no keyboard/mouse interaction. Use `+playdemo` (id shareware demos) or a scripted camera (`+map`, fixed `host_framerate`, fixed `r_...` cvars) with LibreQuake data. Disable console/menu startup uncertainty by starting playback from the command line.
- **Golden cvars**: fixed `host_framerate`; `gl_texturemode GL_NEAREST` or `GL_LINEAR` (no mipmaps); `gl_cull 0`; `gl_dynamic 0` for the first golden set then `1` for a dynamic-light set; `r_wateralpha 1` first then `0.5`/`0.33`; `r_polyblend 0` first; `gl_ztrick 0` (the old z-trick swaps depth ranges every other frame); gamma neutral; no HUD/console for the 3D golden set, HUD later as an alpha-test case. Record the full cvar dump and pak0 sha256.
- **Interposer** (`glcap.so`, C, LD_PRELOAD or replaced libGL for Q2's `dlsym` path):
  - Tracks the real GL state needed to resolve a draw: matrix stacks (MODELVIEW/PROJECTION, load/identity/push/pop/mult), enables, texenv, blendfunc, alphafunc, depth mask/func, cull, viewport, depth range, colour mask, texture bindings per unit, texture objects + parameters, current colour and texcoords.
  - On every `glBegin…glEnd` (and client-array draw) records a **resolved draw batch**: primitive mode, per-vertex {x,y,z, u,v, (u2,v2), r,g,b,a}, and a state-table id containing the effective MVP (projection×modelview as f64), texture ids per unit, texenv, blend, alpha test, depth state, cull, viewport, depth range.
  - Records texture ops: `TEX_DEF` (id, w, h, format, type, mip_level, bytes), `TEX_SUB` (x,y,w,h, bytes — used by GLQuake dynamic lightmaps), `TEX_PARAM`, `TEX_BIND`. Deduplicate unchanged uploads by (id, level, hash).
  - Records `CLEAR` (mask, colour, depth), `SWAP` (frame boundary), `CAP_META` (engine/commit/cvars/pak hash).
  - **Strict allowlist**: any GL entry point outside the recorded subset aborts capture with an error naming the call. This is how we prove the stream is complete instead of silently dropping state.
- **Reference frames**: at each captured frame, the engine's own GL output (llvmpipe) is read back (`glReadPixels` RGBA, 240×160) and stored next to the stream (local only for id data). Cross-check: replaying the stream through Mesa via `glref` should be pixel-identical to the live frame (proves capture completeness; any mismatch is a shim bug, not a Dash bug).

### 5.2 Stream scope and size

- Capture **frames, not whole demos**: e.g., 5–10 representative frames per scene (spawn view, lit room, water view, entity/model close-up, sprite billboards, viewmodel, sky). For Q1 also one sequence of 20–30 consecutive frames of a demo to exercise dynamic lightmaps and turbulent water.
- Size order: a frame is ~1–3k triangles × ~30 bytes + state ≈ 50–200 KB; a 30-frame sequence + palette textures ≈ 10–40 MB. Keep local; commit only a manifest (stream sha256, cvar dump, pak sha256, frame count, reference frame hashes).

### 5.3 What the stream must *not* become

- No engine-side shortcut that calls the driver directly with pre-decoded Quake structures as the only path: the GL-level capture is the contract (it is engine-agnostic and produces the independent GL reference). A BSP-direct fast path can be added later as an optimisation, but never as the sole evidence.
- No CPU rasterizer fallback anywhere in the Dash path: if a feature is missing in RTL, the frame fails or is skipped and reported — it is never "filled in" by the driver. Missing-feature frames are tracked as expected failures.

---

## 6. Staged milestones

Effort is person-weeks for one engineer; RTL work assumed to be done by the RTL owner, reviewed by this workstream. All estimates [A].

| M | Name | Effort | Risk | Depends | Exit criteria |
|---|---|---|---|---|---|
| M0 | Capture contract + census | 0.5–1 wk | Med (old engines on modern Linux) | — | Capture build runs headless at 240×160 on Xvfb; allowlist census lists every GL call/state seen in Q1 and Q2 streams; golden cvars fixed; manifest format frozen; stream v1 spec signed off. |
| M1 | Driver skeleton + v0.8 opaque replay | 1.5–2 wk | Med (stream completeness, clip/UV precision, 512 KiB window) | M0 | `dashreplay` renders one captured world frame (opaque, single texture, lightmap baked/hidden or native if RTL ready) through the **unmodified v0.8 RTL**; readback PPM produced; manifest with counters; diff vs GL reference documented. |
| M2 | RTL pack A (+ tests) | 1–1.5 wk | Med (bit-exact invariants, DP16KD inference) | — (parallel) | RGBA4444+alpha test, modulate blend, depth_wr/depth_test_en, log2u/log2v, 24-bit texel addressing, clear mask merged with bit-exact tests; all v0.8 hashes unchanged. |
| M3 | World lighting + water + sky | 1.5 wk | Med (atlas UVs, depth ties, lightmap scaling) | M1, M2 | Full Q1 world frame (opaque + lightmaps + translucent water + single-layer sky) at 240×160; frame metrics within pre-registered thresholds; emits per-frame report. |
| M4 | Entities + dynamic lightmaps | 1.5–2 wk | Med-High (strips, sprite alpha, per-vertex light, lightmap re-uploads, viewmodel depth range) | M3 | Q1 frame with alias models, sprites, particles (if present), viewmodel; dynamic-light frame where a lightmap block changes; metrics. |
| M5 | Quake II enablement | 2 wk | Med-High (SDL2 capture, multitexture stream, coloured lightmaps, skybox, RGBA pics) | M4 | One Q2 frame (world + skybox + a model/sprite) through RTL; Q2 multitexture draws expanded to two-pass modulate; metrics. |
| M6 | Evidence pack, perf, hardening | 1 wk | Low | M3–M5 | evidence/v0.9-style results.txt (tool versions, commands, hashes, frame metrics, skipped tests); Yosys/nextpnr check of the extended design (if area allows); per-frame RTL cycle counts and projected 35.65 MHz fps; known-limitations list; release checklist for maintainers. |
| v1.0 | Architecture stretch (not v0.9) | 4–8 wk | High | M6 | Command FIFO + vertex/index buffers; second sampler; wider vertex format (vertex shader usable for Quake); mipmaps; per-texel alpha blend; external framebuffer/VRAM for 1280×720; texture cache/LRU; Q3 study. |

### Milestone notes

- **M1 deliberately uses the v0.8 RTL unchanged** so the capture and driver stack is proven without hardware risk. Because the 512 KiB texel window cannot hold a full Quake texture set, M1 renders either a small room's textures with per-frame LRU re-upload, or a single captured frame restricted to the textures it uses; if that is too tight, the texel-address widening (part of M2, a 2-line port change) can be pulled forward.
- **M2 is the only mandatory RTL gate for v0.9.** The list is intentionally tiny. Each item lands as its own commit with its own bit-exact test to keep the "v0.8 hashes unchanged" invariant checkable.
- **M4 risk**: Q1 alias models are triangle strips with per-vertex light and 8-bit 565/4444 skins; sprites need alpha test; particles are tiny alpha-tested quads; GLQuake dynamic lights re-upload changed 128×128 lightmap blocks mid-frame (stream carries `TEX_SUB`/`TEX_DEF`). Depth-range for the viewmodel is driver-side. No new RTL is expected for M4 beyond M2 (per-texel-alpha sky layer is replaced by an alpha-test approximation unless the optional per-texel alpha blend (v0.9-opt) is added).
- **M5 risk**: getting a Q2 capture build headless (SDL2 + GL) and the multitexture call sequence captured correctly. Mitigation: capture the same scene with `gl_ext_multitexture 0` and `1` and check the census; the driver expands both to the same two-pass emission. Q2 coloured vertex light is approximated grayscale; coloured lightmaps are RGB565 and exact.
- **Perf sanity (estimate [A])**: at 240×160, ~1–3k triangles and ~1.3–2× overdraw, a two-pass world frame is ~0.1–0.3 M fragments; at 12–20 cycles/fragment (bilinear, pass 2, alpha-test) that is ~1.5–5 M RTL cycles/frame ≈ 40–140 ms at the 35.65 MHz ECP5 estimate → 7–25 fps projected. Treat as an estimate; M6 measures cycles exactly via the sim bridge and reports them without claiming real-time performance. Simulation throughput: a few seconds per frame in Verilator [A: measure in M1]; frames can run in parallel processes.

---

## 7. Verification strategy

### 7.1 Levels

1. **RTL unit level (hardware track)**: extend the bit-exact reference-model suite (style of `texture.inc`) for every pack A feature: RGBA4444 nearest/bilinear sampling, alpha-test discard (including "no write on discard"), modulate blend rounding, depth_wr=0, depth_test_en=0, non-square wrap/clamp addressing, 24-bit texel base, clear mask. Required: all v0.8 tests and frame hashes unchanged.
2. **Stream completeness (capture)**: strict allowlist; run twice → identical stream bytes and identical reference frame hashes; Mesa replay of the stream vs live engine frame → identical pixels (or a documented shim exception fixed before proceeding).
3. **Translation unit tests (driver)**: synthetic streams with known geometry: UV renormalisation table across w = 4..4096 (compare to f64 reference perspective interpolation; tolerance < 0.05 texel), near-plane clipping cases, guard-band cases, depth quantization, cull winding, strip/fan/polygon expansion, palette/RGBA conversion.
4. **Frame compare vs GL reference (the headline evidence)**:
   - Reference: live engine frame (llvmpipe, RGBA), quantised once to RGB565 with round-to-nearest in `dashdiff` (or captured natively RGB565 with GL dither off — choose one and freeze it).
   - Metrics per frame: mean absolute error per channel (5/6/5 units), percentage of pixels with any channel error > 1 and > 2 code steps, PSNR, plus a coverage mask difference (pixels drawn vs reference non-background) and SSIM optional. Report all of them; never a single "looks fine".
   - Pre-registered thresholds (proposal, to be confirmed after M1 baseline [A]): ≥ 95% pixels within ±1 code step; ≥ 99.5% within ±2; MAE < 1.0/31; no frame accepted with a visible structural artefact (silhouette shift > 1 px, missing/extra surface, wrong lightmap).
   - Diff heat maps + reference + Dash frame side by side in the evidence sheet.
5. **Honesty manifest**: per frame: triangles submitted/after clip, texels requested, colour-modulate passes, alpha-tested discards, fragment-shader invocations, RTL cycles, readback checksum. Zero draws or zero cycles = failed run.

### 7.2 Expected, pre-registered differences (documented, not bugs)

| Source | Direction | Mitigation |
|---|---|---|
| 4-bit alpha vs 8-bit | water/polyblend alpha ±1/32 | accept; visible only in flat overlays |
| No mipmaps | minified textures alias/shimmer | reference captured without mipmaps; document |
| Alpha sky layer via alpha test (no per-texel blend) | hard cloud edges on sky | accept in v0.9; per-texel alpha blend is v1.0 |
| Integer vertex coordinates | silhouette edges ±0.5 px | tolerance metrics; subpixel raster in v1.0 |
| Fixed-point filtering vs GL_LINEAR | ±1 LSB on bilinear edges | RGB565 quantisation tolerance |
| Lightmap UV rounding / atlas edges | ±1 LSB in lit areas | tolerance; verify atlas clamping |
| Two-pass vs single-pass depth ties | coplanar surfaces may differ | reference cvar set avoids coplanar decals; document |
| Grayscale vertex light for Q2 | coloured model highlights lost | known limitation; v1.0 RGB interpolators |
| Clipping numeric differences | boundary pixels | clip_test.cpp already shows 39/786, 82/710 edge diffs |

### 7.3 What cannot be verified without hardware keyboard/display

- **Can be done fully headless**: everything in M0–M6 — capture via demo playback/scripted camera with no input; Xvfb + Mesa; RTL sim producing RGB565/PPM; diff reports; Yosys/nextpnr map/route estimates; cycle counts and projected fps.
- **Cannot be verified**: physical display output (240×160 panel / 720p), real-time frame rate and latency on the ECP5 board, interactive input and gameplay, sound, network/multiplayer, external SDRAM/VRAM interface behaviour and throughput, board-level ECP5 timing closure (only nextpnr estimates for the extended design), and any "playable" claim. Those remain v1.0 hardware-track items and must be reported as unverified.

---

## 8. Risks and mitigations

| # | Risk | Likelihood | Impact | Mitigation |
|---|---|---|---|---|
| R1 | Capture stream misses state (silent rendering differences) | Med | High | Strict GL allowlist (unknown call = abort); Mesa replay-of-stream vs live frame identical check; census review in M0 |
| R2 | Unavoidable GL-vs-Dash differences (mipmaps, per-texel alpha, subpixel) break the comparison metric | Med | Med | Capture reference in the same configuration (no mips, GL_LINEAR/NEAREST); pre-registered tolerances; pack per-texel alpha/index into v0.9-opt if sky/sprites fail |
| R3 | UV precision/range errors in driver (iw scaling, wrap seams) | Low after §3.5 | High | Per-triangle K renormalisation; unit tests across w=4..4096; extent check and triangle splitting; 8-bit texel coordinate invariant test |
| R4 | Texture working set exceeds 512 KiB (v0.8) | High in M1 | Med | Pull tex_addr widening forward; LRU re-upload for M1; 32 MiB sim array |
| R5 | RTL changes break bit-exact v0.8 guarantees | Med | High | One feature per commit; reference-model tests; full v0.8 suite + hashes before merge; single read/write port invariant for pixels/zbuf |
| R6 | Verilator frame time too long for iteration | Med | Med | Freeze-frame captures; parallel frames in separate processes (pattern: demo7 xargs -P); per-frame cycle budget in manifest |
| R7 | Q2 capture build pain (SDL2, GL loader, multitexture) | Med | Med | M5 only; Q1 default path independent; capture both multitexture on/off; allow Q2 subset scene |
| R8 | Licensing violation (id data committed) | Low with rules | High | .gitignore capture/out; manifest-only commits; LibreQuake for committed evidence; check every evidence file for data origin |
| R9 | Scope creep toward Q3 / real-time | Med | Med | This document's feature matrix: v0.9-min vs v1.0; Q3 only a written study |
| R10 | "Looks fine" acceptance creep | Med | Med | Metrics + thresholds defined before seeing M3 results; structural failures are hard fails regardless of MAE |

---

## 9. Ten-item prioritized checklist

1. **[P0] Freeze the capture contract (M0).** Stream v1 format, golden cvars, engine commit + patches, pak sha256, manifest schema. *Done when*: two capture runs are byte-identical (stream + reference frame hashes) and the census of GL calls/states is recorded for Q1 (and Q2 if the build is ready).
2. **[P0] Build the glcap interposer with a strict allowlist and reference readback (M0).** *Done when*: any GL call outside the allowlist aborts capture, and a Mesa replay of the stream matches the live engine frame exactly.
3. **[P0] Rust driver core: stream → resolved draws → driver T&L/clip/UV → Dash v0.8 commands via the Verilator bridge (M1).** *Done when*: one captured opaque world frame renders through the **unmodified v0.8 RTL** from `read_pixel` readback, with a manifest and a diff report.
4. **[P0] Land RTL pack A with bit-exact tests (M2).** 24-bit texel addressing; log2u/log2v; RGBA4444 + alpha test; `depth_wr`/`depth_test_en`/`blend_op` (alpha, modulate, add); clear mask; free register 0x0C. *Done when*: new unit tests pass and every v0.8 hash is unchanged.
5. **[P1] Two-pass modulate lightmaps (M3).** Driver lightmap atlas bookkeeping + pass-2 emission (depth-write off, LEQUAL, blend_op=MODULATE, light 255). *Done when*: a fully lit opaque Q1 world frame passes the pre-registered metrics.
6. **[P1] Translucency, sky and viewmodel (M3).** Water/lava (4-bit alpha, depth-write off), single-layer scrolled sky, `r_polyblend` overlay (depth-test off), depth-range remap for the viewmodel in the driver. *Done when*: water/sky frame passes metrics and known sky approximation is documented.
7. **[P1] Entities (M4).** Alias models (strip expansion, per-vertex light from glColor, RGBA4444 skins), alpha-tested sprites, particles, dynamic lightmap re-uploads from the stream. *Done when*: entity frame passes metrics; census counters show sprites discarded correctly.
8. **[P2] Quake II capture and replay (M5).** Yamagi/id Q2 headless build; multitexture draws expanded to two-pass modulate; coloured lightmaps; skybox; RGBA pics; TRANS33/66. *Done when*: one Q2 frame passes metrics (with grayscale-vertex-light limitation recorded).
9. **[P1] Evidence pack, performance and release notes (M6).** results.txt with tool versions/commands/hashes, frame contact sheets (LibreQuake or local id data excluded), per-frame cycle counts and projected fps, Yosys/nextpnr map of the extended RTL, known-limitations list, skipped-tests list. *Done when*: a fresh checkout reproduces the hashes and the maintainers can cut v0.9.
10. **[P2] Decide the v1.0 architecture from measurements (post-M6).** Command FIFO + vertex/index buffers; second sampler; wider vertex/matrix formats; per-texel alpha blend; mipmaps; external VRAM/LRU; 1280×720 external framebuffer; Q3 study. *Done when*: a one-page decision record with cycle/area data chooses what goes into v1.0.

---

## Appendix A — capture stream v1 (sketch)

File header: magic `DGCAP001` (8 bytes), u32 version, u32 flags, u32 frame_count, u64 reserved.
Every record: `u32 type; u32 payload_bytes; payload ` (little-endian).

| Type | Name | Payload |
|---|---|---|
| 0x01 | FRAME_BEGIN | u32 frame, u32 width, u32 height, u64 capture_time_us |
| 0x02 | FRAME_END | — (after swap) |
| 0x10 | STATE | u32 state_id; f64 mvp[16]; u32 tex_unit[2]; u8 texenv[2]; u8 blend_en, blend_src, blend_dst; u8 alpha_test_en, alpha_func, alpha_ref8; u8 depth_test_en, depth_func, depth_mask; u8 cull_en, cull_face; i32 viewport[4]; f32 depth_range[2]; u8 color_mask[4] |
| 0x11 | STATE_REF | draw uses an existing state_id (emitted inline in DRAW) |
| 0x20 | DRAW | u32 state_id, u32 prim (TRIANGLES/STRIP/FAN/QUADS/POLYGON), u32 vertex_count, then vertices: f32 x,y,z; f32 u,v; f32 u2,v2 (if multitexture flag); u8 r,g,b,a |
| 0x30 | TEX_DEF | u32 tex_id, u32 level, u32 width, u32 height, u32 internal_format, u32 format, u32 type, bytes |
| 0x31 | TEX_SUB | u32 tex_id, u32 level, u32 x, u32 y, u32 w, u32 h, u32 format, u32 type, bytes |
| 0x32 | TEX_PARAM | u32 tex_id, u32 pname, u32 value |
| 0x33 | TEX_BIND | u32 unit, u32 tex_id |
| 0x40 | CLEAR | u32 mask, f32 rgba[4], f32 depth |
| 0x50 | CAP_META | length-prefixed UTF-8 JSON (engine, commit, cvars, pak sha256, host) |
| 0x7F | END | — |

Notes: matrices are recorded as the resolved projection×modelview product in f64 (shim computes from f32 inputs). MULTITEXCOORD attributes are present only for multitexture draws (Q2). Version bumps are required for layout changes; a stream with an unknown type is a hard error.

## Appendix B — fragment programs for Quake (assembler syntax, `tools/shader_asm.rs` compatible)

```
; q1_world.s — two-sampler single-pass world combine (v1.0) or lightmap-tint experiments.
; Requires: normalised inputs (fsh_norm), in4..in6 -> r13..r15, u0 = 255.0
mul r8, r1, r13
mul r9, r2, r14
mul r10, r3, r15
mul r8, r8, r0
mul r9, r9, r0
mul r10, r10, r0
mul r8, r8, u0
mul r9, r9, u0
mul r10, r10, u0
halt

; q1_model.s — alias model: r0 = vertex light (normalised), r1..r3 = skin texel (normalised)
; out = texel * light
mul r8, r1, r0
mul r9, r2, r0
mul r10, r3, r0
mul r8, r8, u0
mul r9, r9, u0
mul r10, r10, u0
halt
```

The v0.9 two-pass path needs no fragment program at all (modulate blend reuses the fixed `shade()` multiplier). Programs above are for the v1.0 single-pass sampler and for per-draw tint effects.

## Appendix C — Quake → Dash attribute mapping (v0.9, driver-side)

| Quake/GL source | Dash input | Encoding |
|---|---|---|
| glVertex object-space (f32) → MVP (f64) | ax,ay,bx,by,cx,cy | integer 11-bit screen coords after clip/round |
| window z (ndc→depth range) | depth, depth_b, depth_c | 16-bit, round(z_win·65535) |
| glColor3f luma (or lightmap-less vertex light) | light_a..c | 8-bit, 255 for white |
| glTexCoord2f (normalized) × texture dims | uw/vw, iw | per-triangle K renormalised (§3.5), texel U in [0,256) |
| glMultiTexCoord unit 1 (lightmap atlas) | pass-2 draw's uw/vw, iw | same rule; tex_base = atlas region base, log2u/v = 7 |
| glBindTexture / glTexImage2D | tex_base, log2u, log2v, tex_fmt | allocator bump; RGBA4444 for alpha sources |
| glBlendFunc(SRC_ALPHA, ONE_MINUS_SRC_ALPHA) + glColor4f alpha | blend_en, alpha[3:0] | round(alpha·15) |
| lightmap pass | blend_op=MODULATE, depth_wr=0 | two-pass driver emission |
| glAlphaFunc(GL_GREATER, 0.666) | alpha_test_en, alpha_thresh | thresh = floor(0.666·15) = 9 (pass if alpha nibble > 9) |
| glDepthMask(0) | depth_wr=0 | — |
| glDisable(GL_DEPTH_TEST) | depth_test_en=0 | also suppresses depth write |
| glClear(DEPTH_BUFFER_BIT) | clear_mask | bit1 only; colour preserved |
| glViewport(0,0,240,160) | W,H parameters | fixed per build |
| glDepthRange(a,b) | depth quantisation | driver applies remap |
| glEnable(GL_CULL_FACE) | — | driver drops back-facing tris |
| Triangle strip/fan/quad/polygon | — | driver expands to independent triangles |

## Appendix D — sources and confidence

| Claim | Confidence | Source |
|---|---|---|
| Dash v0.8 RTL limits, port widths, formats, shader ISA, register map, clipping behaviour | [V] | /workspace/Dash-GPU: gpu.sv, host.sv, xform.sv, shader_core.sv, clip.sv, README.md, CHANGELOG.md, evidence/v0.8/* |
| Quake engine GPL-2.0-or-later, 1999-12-21; id-Software/Quake | [V] | en.wikipedia.org/wiki/Quake_engine; github.com/id-Software/Quake |
| Quake II source GPL, 2001-12-22; id-Software/Quake-2 | [V] | en.wikipedia.org/wiki/Quake_II_engine |
| Shareware pak0.pak is not freely redistributable; whole-archive-with-licence only (SLICNSE.TXT §6) | [V] | pkg.go.dev/github.com/go-quake1/engine README quoting SLICNSE.TXT |
| LibreQuake is free replacement data (BSD-3-Clause; some files CC0) | [V] | Debian DFSG review page for librequake |
| GLQuake: immediate-mode primitives; alpha-test around sprites; MODULATE for alias models; sky two layers with GL_BLEND, 128×128 uploads; water per-vertex turbsin; subdivide at 64 units | [V] | id-Software/Quake WinQuake gl_rmain.c, gl_warp.c, gl_rmisc.c excerpts (fetched) |
| GLQuake/Q2 lightmaps: 128×128 blocks, blocklights[18*18], MAX_LIGHTMAPS 64, LIGHTMAP formats LUMINANCE/RGBA/ALPHA/INTENSITY | [V] | gl_rsurf.cpp (GLQuake-derived) excerpt at android.googlesource.com |
| GLQuake uses SGIS multitexture for single-pass dual texture; Q2 renderer lists GL_EnableMultitexture/GL_MBinder | [V] | gamers.org Q2DP Rendering Library reference |
| 1 texel = 1 world unit at default scale | [V] | Quake Editing Primer (gamers.org) |
| BSP face extents < 256 units | [V] | Quake Specs v3.4, §4 (gamers.org) |
| GLQuake two-pass lightmap combine uses modulate-style blend (GL_ZERO/GL_SRC_COLOR) | [A] | source knowledge; verify via M0 census |
| glAlphaFunc value ~0.666 for sprites | [A] | source knowledge; census |
| GLQuake/Q2 viewmodel depth-range hack (no mid-frame depth clear) | [A] | source knowledge; census will show glDepthRange/glClear sequence |
| Q2: coloured lightmaps, skybox 6×256², TRANS33/66, RF_TRANSLUCENT, RGBA pics, grayscale vs coloured vertex light | [A] | engine knowledge; confirm via M5 census |
| Q2 shareware pak0 licence mirrors Q1 shareware terms | [A] | id shareware practice; confirm with the archive's licence file |
| Texture working-set size (Q1 shareware ≈ several MB at RGB565; Q2 larger) | [A] | estimated; measure in M0 |
| Cycle/fps estimates, effort estimates | [A] | arithmetic from v0.7 benchmark numbers; measure in M6 |
