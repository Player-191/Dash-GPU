# Scene 11 — imported textured mesh (Spot, CC0) on Dash-GPU v0.8

Deliverable for the "complex imported 3D models" goal: an OBJ → C-header asset
pipeline plus a real imported, textured, lit 3D model running through the
Dash-GPU RTL (matrix transform, hardware clipper, perspective-correct bilinear
texturing, per-vertex linear light), rendered as 80 frames (880..959).

Everything lives under `/workspace/swarm/modeldemo`; the original
`/workspace/Dash-GPU` was not modified.

## Quick start

```bash
cd /workspace/swarm/modeldemo/repo

# Rebuild generated headers from the stored OBJ + PNG (both tools are stdlib-only)
python3 tools/obj_import.py assets/spot.obj assets/spot_mesh.h --name SPOT
python3 tools/tex_import.py assets/spot_texture.png assets/spot_tex.h --name SPOT_TEX --size 128

# Build the demo simulator
verilator-cli --cc --exe --build -j 4 --Mdir obj_demo --top-module gpu \
  gpu.sv raster.sv xform.sv shader_core.sv clip.sv frame.cpp -CFLAGS "-DDASH_DEMO"

# Render 80 frames -> frames/880.ppm .. frames/959.ppm (240x160 P6 PPM, 115,215 bytes each)
./obj_demo/Vgpu 11                      # or: make demo11 VERILATOR=verilator-cli

# Faster: 4 parallel workers over a frame subset (new optional DASH_FIRST/DASH_LAST)
rm -f frames/*.ppm
time ( DASH_FIRST=0  DASH_LAST=19 ./obj_demo/Vgpu 11 & DASH_FIRST=20 DASH_LAST=39 ./obj_demo/Vgpu 11 & \
       DASH_FIRST=40 DASH_LAST=59 ./obj_demo/Vgpu 11 & DASH_FIRST=60 DASH_LAST=79 ./obj_demo/Vgpu 11 & wait )

sha256sum -c ../docs/frames_sha256.txt  # 80/80 OK

# Optional A/B switches (scene 11 only)
DASH_MODEL_HOST=1  DASH_FIRST=0 DASH_LAST=0 ./obj_demo/Vgpu 11   # host proj()+emit_tex path
DASH_MODEL_SCALE=2.0 DASH_FIRST=0 DASH_LAST=0 ./obj_demo/Vgpu 11 # oversized mesh -> viewport clipping
```

Build time: ~11–35 s incrementally with cached `obj_demo` model objects
(~160 s first clean build); 80 frames take **3m45s wall / 2m17s CPU** with 4
parallel workers (~1.7 s CPU per frame, 5,858 triangles/frame).

## Repo changes (repo copy only)

| File | Change | Size / lines |
| --- | --- | ---: |
| `tools/obj_import.py` | New. Wavefront OBJ → compact C header, **stdlib only** | 10,151 B, 242 lines |
| `tools/tex_import.py` | New. PNG → RGB565 header (zlib decode, box filter), **stdlib only** | 6,323 B, 170 lines |
| `assets/spot.obj` | New. Original Spot triangulated OBJ (CC0, see license below) | 330,624 B |
| `assets/spot_texture.png` | New. Original 1024×1024 Spot texture | 78,699 B |
| `assets/spot_LICENSE.txt` | New. Verbatim README from the Spot archive (public-domain dedication) | 903 B |
| `assets/spot_mesh.h` | New, generated: quantized mesh arrays | 213,207 B |
| `assets/spot_tex.h` | New, generated: 128×128 RGB565 texture | 118,052 B |
| `demo.inc` | Scene 11 (`sc_model`, lines 708–862), `case 11` (line 877), optional `DASH_FIRST`/`DASH_LAST` subset (lines 886–896) | +164 / −2 lines |
| `Makefile` | New `demo11` target (line 85) | +6 lines |

Assets total **741,485 B (< 1 MB)**; no binaries or build caches added (the
Verilator build directories and `frames/` are already git-ignored).

## OBJ pipeline (`tools/obj_import.py`)

- Parses `v`, `vt`, `vn`, `f`; corner forms `v`, `v/vt`, `v//vn`, `v/vt/vn`;
  negative (relative) indices; triangles, quads and convex n-gons (fan
  triangulation). Other records are ignored.
- If a face corner has no normal, smooth area-weighted normals are computed
  from the triangles, welded by position so UV seams keep identical normals.
- Face corners are deduplicated into one vertex buffer keyed by (v, vt, vn).
- Quantized, compact output (all little arrays, flat, x fastest):
  - `<NAME>_POS` `int16_t` = round(pos × `<NAME>_POS_SCALE`) (default 8192 → ±4 range, 1.2e-4 step)
  - `<NAME>_NRM` `int8_t` = round(unit normal × 127)
  - `<NAME>_UV` `uint16_t` = round(uv × 65535), uv wrapped into [0,1) with `u - floor(u)`
  - `<NAME>_IDX` `uint16_t` triangle indices (CCW); >65535 unique vertices raises an error.

Spot conversion: **OBJ 2,930 v / 3,225 vt / 0 vn / 5,856 triangles → 3,225
unique vertices, 5,856 triangles** (normals computed smooth, area-weighted).
Object-space bbox (−0.4716, −0.7368, −0.6689) .. (0.4716, 0.9536, 1.0490);
raw UV range (−0.0522, 0.1112) .. (0.9891, 1.0007), wrapped to [0,1).

`tools/tex_import.py` decodes non-interlaced 8-bit PNGs with `zlib` (all
five filter types), box-filters to a power-of-two square and packs RGB565
(5/6/5, rounded) in the GPU's `t[v*n+u]` top-row-first layout:
1024×1024 RGB → **128×128 RGB565** (16,384 texels, 32 KiB of texture memory).
The stdlib PNG decoder was checked against PIL: 0 mismatched samples and
≤1/255 per-channel difference on the box filter.

## Asset source and license

- **Model:** "Spot" (triangulated mesh + texture) by Keenan Crane, Carnegie
  Mellon University — *Keenan's 3D Model Repository*.
  - Page: https://www.cs.cmu.edu/~kmcrane/Projects/ModelRepository/
  - Archive downloaded (332 KB): https://www.cs.cmu.edu/~kmcrane/Projects/ModelRepository/spot.zip
  - Files taken: `spot_triangulated.obj` → `assets/spot.obj`,
    `spot_texture.png` → `assets/spot_texture.png`, `README.txt` → `assets/spot_LICENSE.txt`.
  - License: the archive README states *"As the sole author of this data, I
    hereby release it into the public domain."*; the repository page marks the
    model **CC0 1.0 Universal (public domain dedication)**. No attribution is
    required; credited here for provenance.
- **Procedural floor texture** `t_tiles(64)` in `demo.inc`: project-original.

## Scene 11 design (`demo.inc:708-862`)

- **Loop:** 80 frames, `t = 2π·n/80`, frames 880..959. Spot makes one full
  turn per loop (`roty(t)`, starts face-on), camera sways ±0.28 rad.
- **Camera:** `trans(0, 0.30, 4.8) · rotx(−0.26) · roty(0.28 sin t)`.
- **Model:** `trans(0, −0.129, −0.2376) · roty(t) · scale(1.25)`; feet on the
  floor plane y = −1.05; UVs converted from OBJ (v up) to texture-memory rows
  (`(1−v)·128` texels); texture is the 128×128 RGB565 Spot texture (bilinear,
  wrap).
- **Lighting:** per-vertex linear light `lit(n) = clamp(round(52 + 203·max(0,
  LDIR·n)), 0, 255)` from the smooth vertex normals transformed to camera
  space; the RTL interpolates it with the same 16-bit interpolator as every
  other demo. No specular, no per-pixel lighting.
- **Default mesh path — RTL foreground path:**
  - `xform_en=1`, `vsh_en=0`, `clip_en=1`, `tex_en=1`, `smooth_en=1`,
    `tex_bilinear=1`, `blend_en=0`.
  - Host builds the camera·model affine matrix in Q6.12 (rows 0/1 pre-scaled
    by `FOC/(W/2)=1.25` and `FOC/(H/2)=1.875` so the RTL viewport transform
    `(W/2 + W/2·x/w, H/2 − H/2·y/w)` matches `proj()`'s focal length 150 px),
    passes object-space vertices (Q6.12), per-vertex `light`, `depth = 65536 −
    32768/w`, and the 1/w perspective texture encoding `iw = clamp(round(255/w))`,
    `uw = (round(u·256)·iw + 128) >> 8` (same as `cvof`), where `w` is computed
    from the same quantized matrix row 3 the hardware multiplies.
  - Every mesh triangle goes through `xform.sv` (fixed 4×4 MAC) → `clip.sv`
    (homogeneous near plane w ≥ 1/16, perspective project, viewport rectangle
    clip) → raster → 16-bit depth test → perspective-correct bilinear texture
    fetch → light multiply → RGB565 write.
- **Floor:** 2 triangles (slate tiles, `t_tiles(64)`, UV 0..96 / 0..128
  texels), emitted through the existing host `emit_tex` path (`host_tri`;
  Sutherland–Hodgman screen clip in double precision, RTL perspective/bilinear
  texturing + RTL light interpolation).
- **`DASH_MODEL_HOST=1`** renders the same 5,856 mesh triangles through the
  scenes 0–9 host path (`proj()` + `emit_tex`) for A/B verification.
- **`DASH_MODEL_SCALE=2.0`** enlarges the mesh so it crosses the bottom screen
  border, exercising hardware viewport clipping of mesh triangles.
- **`DASH_FIRST` / `DASH_LAST`** select an inclusive frame subset so the 80
  frames can be rendered in parallel; default behaviour is unchanged
  (`./obj_demo/Vgpu 11` still renders all 80).

## Verification (all run in this session)

**Frame output.** 80/80 files `frames/880.ppm .. frames/959.ppm`, contiguous,
every file 115,215 B with a valid `P6 240 160 255` header, non-blank (185–363
unique colours per sampled frame; ~31–33 % background pixels). SHA-256 of all
80 frames in `docs/frames_sha256.txt`, e.g.

```
86e245d904cbacc1ea1d581890f6da172005eaeb651446560425636b9a1bdbc2  frames/880.ppm
6ccfa871d1fa2780bd2016d9fd3900ddf7a4dfcb5a976eebfa103065304b6c74  frames/881.ppm
3c3ea4f2d80b7e37c9e1eb3b74135595798a268cad25822f151de9cc5af81752  frames/959.ppm
```

**Visual check.** Viewed frames 880 (face-on), 900 (3/4 side), 920 (back),
940 (3/4 front), 959 (loop close) plus the 3×3 contact sheet and the 80-frame
GIF. Face texture (eyes, snout, nostrils), spots, ears and hooves map
correctly and rotate with the model; smooth normals give continuous shading;
the slate floor tiles converge in perspective. `docs/model_sheet.png` is the
3×3 sheet (2× nearest), `docs/model_frame_*.png` are 3× enlargements (720×480),
`docs/model_demo.gif` is the native 240×160 loop.

**RTL matrix+clip path vs host double-precision path** (pixel diff, 38,400 px/frame,
max channel difference in 0..255):

| Frame | max | mean | px > 8 | px > 16 | px > 40 |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 880 (face) | 25 | 0.0024 | 4 | 2 | 0 |
| 900 (side) | 28 | 0.0042 | 6 | 1 | 0 |
| 920 (back) | 123 | 0.0254 | 24 | 17 | 9 |
| 940 (3/4) | 99 | 0.0162 | 17 | 10 | 4 |

The handful of differing pixels are isolated silhouette/texel-edge pixels
where Q6.12 matrix rounding and 8-bit `iw` quantization pick a neighbouring
texel; 99.94–99.99 % of pixels are identical. See `docs/model_hw_vs_host_900.png`
(RTL | host | diff×6).

**Hardware clipping check.** With `DASH_MODEL_SCALE=2.0` (frame 880) the mesh
is cut by the bottom border (240 foreground pixels on the bottom row, 456 on
the frame border). RTL `clip.sv` output vs host `clip_screen` reference:
max 107, mean 0.0357, 38 px > 8, 2 px > 40 — visually identical clipped
silhouette (`docs/model_clip_overscan_880.png`). With the default camera the
mesh stays inside the viewport, so those 5,856 triangles/frame exercise the
clipper's trivial-accept path; the overscan run exercises real viewport
clipping of mesh triangles.

**Independent sanity check (development).** A small NumPy/PIL software
rasteriser was used to preview the same OBJ + texture and confirm UV
orientation, normal direction and model facing before wiring the scene.

## Notes, limitations, findings

1. **No normals in the Spot OBJ** → `obj_import.py` computes area-weighted
   smooth normals; lighting is Gouraud (per-vertex) with the existing `lit()`
   model.
2. **RTL vertex shader path not used for the mesh.** The v0.8 programmable
   vertex shader (`vsh_en=1`, scene 10) has only three vertex inputs (x, y, z)
   and computes light from object-space z; there is no room for a normal. Scene
   11 therefore uses the fixed Q6.12 matrix path (`xform_en=1`, `vsh_en=0`)
   with host-supplied per-vertex light and `clip_en=1`, which is the only way
   to feed true normal lighting through the hardware clipper today.
3. **Clipper seam on shared clipped edges (finding for `clip.sv` owners).**
   When the 2-triangle floor quad was sent through `clip_en`, a dotted 1-px
   seam appeared along the shared diagonal: both triangles compute the
   viewport-border intersection of the shared edge independently, in opposite
   directions, with truncating integer division in `sv_cross`, so the two
   copies of the same vertex differ by up to 1 px. The demo avoids this by
   drawing the floor via `emit_tex` (double-precision `clip_screen`) and the
   mesh via `clip.sv` (where any such mismatch is confined to isolated
   silhouette pixels). Canonical edge ordering or round-to-nearest in
   `sv_cross` would remove the seam.
4. **UV range limit.** `U_fix`/`V_fix` are 16-bit 8.8 fixed point, so texel
   coordinates must stay below 256. Spot uses a 128-texel texture; floor UVs
   are 0..96 × 0..128 texels.
5. **8-bit `iw` quantization.** `iw = clamp(round(255/w), 0, 255)` on a
   surface spanning w≈2..26 gives sub-texel UV drift (≤ ~0.7 texel measured on
   the floor) versus exact float perspective. This is the existing demo
   convention, not new to scene 11.
6. **No mip-maps.** Distant floor tiles alias slightly (as in scenes 6/9); the
   floor texture is deliberately low-contrast so the model stays dominant.
7. **Triangle budget.** 5,856 triangles/frame is close to scene 6's 4,608-triangle
   torus; 80 frames at 1.7 s CPU each, no changes to RTL, testbenches or
   texture-memory layout were needed. Texture-memory use: existing scenes
   0–10 take bases 0..23,551; Spot (16,384 texels) is uploaded at base 23,552
   and the floor tiles (4,096) at 39,936 → 44,032 of 262,144 texels used.
8. **Not run:** the full `make test` suite (no RTL was modified). The existing
   `clip_test`/`shader_test` were not re-run in this workstream.

## Evidence files (`/workspace/swarm/modeldemo/docs`)

| File | Description |
| --- | --- |
| `model_demo.md` | This document |
| `model_sheet.png` | 3×3 contact sheet, frames 880/890/900/910/920/930/940/950/959, 2× nearest, with t values (1440×1008) |
| `model_frame_880.png`, `model_frame_900.png`, `model_frame_920.png`, `model_frame_940.png` | 3× enlargements (720×480) of face, side, back and 3/4-front frames |
| `model_demo.gif` | All 80 frames, native 240×160, 62 ms/frame |
| `model_hw_vs_host_900.png` | RTL matrix+clip vs host proj path vs diff×6 (frame 900) |
| `model_clip_overscan_880.png` | Hardware-clipped mesh (DASH_MODEL_SCALE=2.0) vs host clip reference |
| `frames_sha256.txt` | SHA-256 of frames/880.ppm … frames/959.ppm (run from `repo/`) |

Frame PPMs themselves stay in `repo/frames/` (git-ignored, ~9.2 MB).
