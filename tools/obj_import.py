#!/usr/bin/env python3
"""Wavefront OBJ -> compact C header for the Dash-GPU demo scenes.

Standard library only (no third-party modules).

Supported OBJ subset
  v  x y z          vertex positions (required)
  vt u v            texture coordinates (optional; default 0,0)
  vn x y z          vertex normals (optional; smooth normals are computed
                    when a face corner has no normal)
  f  a b c [d ...]  triangles, quads or convex n-gons (fan triangulated);
                    corner forms v, v/vt, v//vn, v/vt/vn; negative
                    (relative) indices are resolved as in the OBJ spec.

Output header layout (all arrays indexed flat, x fastest):
  #define <NAME>_NV        unique (v,vt,vn) vertices
  #define <NAME>_NT        triangles
  #define <NAME>_POS_SCALE positions are int16_t * (1/POS_SCALE)
  static const int16_t  <NAME>_POS[NV*3]  positions, int16 quantized
  static const int8_t   <NAME>_NRM[NV*3]  unit normals, int8 (/127)
  static const uint16_t <NAME>_UV [NV*2]  uv in [0,1], uint16 (/65535)
  static const uint16_t <NAME>_IDX[NT*3]  triangle indices (counter-clockwise)

UVs are wrapped into [0,1) (u - floor(u)) so tiled/repeat sampling works
with a single 16-bit value; the demo converts OBJ's bottom-left origin to
the texture-memory top-left row order when it samples.

Usage:
  python3 tools/obj_import.py assets/spot.obj assets/spot_mesh.h --name SPOT
"""
import argparse
import math
import os
import sys


def parse_obj(path):
    pos, uv, nrm = [], [], []
    faces = []  # list of corner tuples (vi, ti, ni) with 0-based / -1 = none
    with open(path, "r", encoding="utf-8", errors="replace") as fh:
        for lineno, line in enumerate(fh, 1):
            s = line.strip()
            if not s or s[0] == "#":
                continue
            p = s.split()
            tag = p[0]
            if tag == "v" and len(p) >= 4:
                pos.append((float(p[1]), float(p[2]), float(p[3])))
            elif tag == "vt" and len(p) >= 3:
                uv.append((float(p[1]), float(p[2])))
            elif tag == "vn" and len(p) >= 4:
                nrm.append((float(p[1]), float(p[2]), float(p[3])))
            elif tag == "f" and len(p) >= 4:
                corners = []
                for tok in p[1:]:
                    bits = tok.split("/")

                    def idx(s, n):
                        if s == "":
                            return -1
                        i = int(s)
                        return i - 1 if i > 0 else n + i

                    vi = idx(bits[0], len(pos))
                    ti = idx(bits[1], len(uv)) if len(bits) > 1 else -1
                    ni = idx(bits[2], len(nrm)) if len(bits) > 2 else -1
                    if vi < 0 or vi >= len(pos):
                        raise ValueError("%s:%d: bad vertex index %r" % (path, lineno, tok))
                    if ti >= len(uv):
                        raise ValueError("%s:%d: bad texcoord index %r" % (path, lineno, tok))
                    if ni >= len(nrm):
                        raise ValueError("%s:%d: bad normal index %r" % (path, lineno, tok))
                    corners.append((vi, ti, ni))
                faces.append(corners)
            # o, g, s, usemtl, mtllib, l, p: ignored
    if not pos or not faces:
        raise ValueError("%s: no geometry found" % path)
    return pos, uv, nrm, faces


def triangulate(faces):
    """Fan-triangulate every face; returns corner triples and a per-triangle
    list of source face ids (for area-weighted smooth normals)."""
    tris = []
    for fid, c in enumerate(faces):
        for i in range(1, len(c) - 1):
            tris.append((fid, (c[0], c[i], c[i + 1])))
    return tris


def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def normalize(v):
    l = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
    if l < 1e-20:
        return (0.0, 1.0, 0.0)
    return (v[0] / l, v[1] / l, v[2] / l)


def build(path, name, pos_scale):
    pos, uv, nrm, faces = parse_obj(path)
    tris = triangulate(faces)

    # Compute area-weighted smooth normals per *position* (welding vertices
    # that share coordinates, so UV seams do not show lighting seams).  Only
    # used for corners whose OBJ face had no vn.
    need_smooth = any(c[2] < 0 for _, tri in tris for c in tri)
    smooth = None
    if need_smooth:
        acc = {}
        for _, tri in tris:
            a, b, c = pos[tri[0][0]], pos[tri[1][0]], pos[tri[2][0]]
            fn = cross(sub(b, a), sub(c, a))  # length = 2*area
            for corner in tri:
                k = pos[corner[0]]
                cur = acc.get(k)
                acc[k] = fn if cur is None else (cur[0] + fn[0], cur[1] + fn[1], cur[2] + fn[2])
        smooth = {k: normalize(v) for k, v in acc.items()}

    # Deduplicate (position, uv, normal) corner tuples into a vertex buffer.
    vmap = {}
    vpos, vuv, vnrm = [], [], []
    idx = []
    for _, tri in tris:
        for vi, ti, ni in tri:
            p = pos[vi]
            if ni >= 0:
                n = normalize(nrm[ni])
            else:
                n = smooth[p]
            t = uv[ti] if ti >= 0 else (0.0, 0.0)
            key = (vi, ti if ti >= 0 else -1, ni)
            k = vmap.get(key)
            if k is None:
                k = len(vpos)
                if k >= 65536:
                    raise ValueError("more than 65535 unique vertices; uint16 indices overflow")
                vmap[key] = k
                vpos.append(p)
                vuv.append(t)
                vnrm.append(n)
            idx.append(k)
    nv = len(vpos)
    nt = len(idx) // 3

    # Quantize.
    qpos = []
    for p in vpos:
        for c in p:
            q = int(round(c * pos_scale))
            if q < -32768 or q > 32767:
                raise ValueError("position %r out of int16 range at scale %g (use a smaller --pos-scale)" % (p, pos_scale))
            qpos.append(q)
    qnrm = [max(-127, min(127, int(round(n[i] * 127.0)))) for n in vnrm for i in range(3)]
    quv = []
    for u, v in vuv:
        for c in (u, v):
            w = c - math.floor(c)          # wrap into [0,1)
            q = int(round(w * 65535.0))
            if q > 65535:
                q = 65535
            quv.append(q)

    # Emit header.
    lines = []
    lines.append("// Generated by tools/obj_import.py from %s -- do not edit." % os.path.basename(path))
    lines.append("// vertices:%d triangles:%d pos-scale:%g normals:%s" % (
        nv, nt, pos_scale, "computed smooth (OBJ has no vn)" if need_smooth else "OBJ vn"))
    lines.append("#ifndef %s_MESH_H" % name)
    lines.append("#define %s_MESH_H" % name)
    lines.append("#include <stdint.h>")
    lines.append("#define %s_NV %d" % (name, nv))
    lines.append("#define %s_NT %d" % (name, nt))
    lines.append("#define %s_POS_SCALE %g" % (name, pos_scale))
    lines.append("// positions: int16 = round(x * POS_SCALE)")
    lines.append("static const int16_t %s_POS[%s_NV*3] = {" % (name, name))
    for i in range(0, len(qpos), 12):
        lines.append("  " + ",".join(str(x) for x in qpos[i:i + 12]) + ",")
    lines.append("};")
    lines.append("// unit normals: int8 = round(n * 127)")
    lines.append("static const int8_t %s_NRM[%s_NV*3] = {" % (name, name))
    for i in range(0, len(qnrm), 24):
        lines.append("  " + ",".join(str(x) for x in qnrm[i:i + 24]) + ",")
    lines.append("};")
    lines.append("// texture coordinates (OBJ convention, wrapped to [0,1]): uint16 = round(uv * 65535)")
    lines.append("static const uint16_t %s_UV[%s_NV*2] = {" % (name, name))
    for i in range(0, len(quv), 16):
        lines.append("  " + ",".join(str(x) for x in quv[i:i + 16]) + ",")
    lines.append("};")
    lines.append("// triangle indices, counter-clockwise")
    lines.append("static const uint16_t %s_IDX[%s_NT*3] = {" % (name, name))
    for i in range(0, len(idx), 18):
        lines.append("  " + ",".join(str(x) for x in idx[i:i + 18]) + ",")
    lines.append("};")
    lines.append("#endif")
    header = "\n".join(lines) + "\n"

    xs = [p[0] for p in vpos]
    ys = [p[1] for p in vpos]
    zs = [p[2] for p in vpos]
    us = [t[0] for t in vuv]
    vs = [t[1] for t in vuv]
    stats = {
        "obj_vertices": len(pos), "obj_uvs": len(uv), "obj_normals": len(nrm),
        "obj_faces": len(faces), "triangles": nt, "vertices": nv,
        "bbox": ((min(xs), min(ys), min(zs)), (max(xs), max(ys), max(zs))),
        "uv_range": ((min(us), min(vs)), (max(us), max(vs))),
        "computed_normals": need_smooth, "header_bytes": len(header.encode()),
    }
    return header, stats


def main():
    ap = argparse.ArgumentParser(description="Wavefront OBJ to Dash-GPU C header (stdlib only)")
    ap.add_argument("obj", help="input .obj file")
    ap.add_argument("out", help="output .h file")
    ap.add_argument("--name", default="MESH", help="uppercase C symbol prefix (default MESH)")
    ap.add_argument("--pos-scale", type=float, default=8192.0, help="int16 fixed-point scale for positions (default 8192)")
    a = ap.parse_args()
    name = a.name.upper()
    if not name.isidentifier():
        ap.error("--name must be a valid C identifier")
    header, st = build(a.obj, name, a.pos_scale)
    os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
    with open(a.out, "w", encoding="utf-8") as fh:
        fh.write(header)
    print("wrote %s (%d bytes)" % (a.out, st["header_bytes"]))
    print("OBJ: %d v, %d vt, %d vn, %d faces -> %d vertices, %d triangles" % (
        st["obj_vertices"], st["obj_uvs"], st["obj_normals"], st["obj_faces"], st["vertices"], st["triangles"]))
    print("bbox %s .. %s" % (tuple(round(x, 4) for x in st["bbox"][0]), tuple(round(x, 4) for x in st["bbox"][1])))
    print("uv   %s .. %s  (wrapped to [0,1))" % (tuple(round(x, 4) for x in st["uv_range"][0]), tuple(round(x, 4) for x in st["uv_range"][1])))
    print("normals: %s" % ("computed smooth (OBJ had none)" if st["computed_normals"] else "from OBJ vn"))


if __name__ == "__main__":
    main()
