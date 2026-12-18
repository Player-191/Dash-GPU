#!/usr/bin/env python3
"""PNG -> RGB565 C header for the Dash-GPU texture memory (stdlib only).

Decodes non-interlaced 8-bit PNGs (grey, RGB, palette, grey+alpha, RGBA)
with zlib, box-filters the image down to a power-of-two square texture and
emits a uint16_t RGB565 array (top row first) matching the GPU's t[v*n+u]
texture layout.  No third-party modules.

Usage:
  python3 tools/tex_import.py assets/spot_texture.png assets/spot_tex.h --name SPOT_TEX --size 128
"""
import argparse
import os
import struct
import sys
import zlib


def read_png(path):
    with open(path, "rb") as fh:
        data = fh.read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("%s: not a PNG file" % path)
    pos = 8
    idat = bytearray()
    w = h = depth = ctype = interlace = None
    palette = None
    trns = None
    while pos < len(data):
        (ln,) = struct.unpack(">I", data[pos:pos + 4])
        ctag = data[pos + 4:pos + 8]
        chunk = data[pos + 8:pos + 8 + ln]
        pos += 12 + ln
        if ctag == b"IHDR":
            w, h, depth, ctype, _comp, _filt, interlace = struct.unpack(">IIBBBBB", chunk)
        elif ctag == b"PLTE":
            palette = chunk
        elif ctag == b"tRNS":
            trns = chunk
        elif ctag == b"IDAT":
            idat += chunk
        elif ctag == b"IEND":
            break
    if w is None:
        raise ValueError("%s: missing IHDR" % path)
    if depth != 8 or interlace != 0:
        raise ValueError("%s: only 8-bit non-interlaced PNGs are supported (depth=%s interlace=%s)" % (path, depth, interlace))
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[ctype]
    raw = zlib.decompress(bytes(idat))
    stride = w * channels
    rows = []
    prev = bytearray(stride)
    p = 0
    for _y in range(h):
        ftype = raw[p]
        p += 1
        line = bytearray(raw[p:p + stride])
        p += stride
        if ftype == 1:      # Sub
            for i in range(channels, stride):
                line[i] = (line[i] + line[i - channels]) & 255
        elif ftype == 2:    # Up
            for i in range(stride):
                line[i] = (line[i] + prev[i]) & 255
        elif ftype == 3:    # Average
            for i in range(stride):
                a = line[i - channels] if i >= channels else 0
                line[i] = (line[i] + ((a + prev[i]) >> 1)) & 255
        elif ftype == 4:    # Paeth
            for i in range(stride):
                a = line[i - channels] if i >= channels else 0
                b = prev[i]
                c = prev[i - channels] if i >= channels else 0
                pa = abs(b - c)
                pb = abs(a - c)
                pc = abs(a + b - 2 * c)
                pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                line[i] = (line[i] + pr) & 255
        elif ftype != 0:
            raise ValueError("%s: unknown PNG filter %d" % (path, ftype))
        rows.append(line)
        prev = line
    # Expand to RGB triples.
    rgb = []
    for line in rows:
        out = bytearray(w * 3)
        if ctype == 2:
            out[:] = line
        elif ctype == 6:
            for x in range(w):
                out[3 * x:3 * x + 3] = line[4 * x:4 * x + 3]
        elif ctype == 0:
            for x in range(w):
                g = line[x]
                out[3 * x:3 * x + 3] = bytes((g, g, g))
        elif ctype == 4:
            for x in range(w):
                g = line[2 * x]
                out[3 * x:3 * x + 3] = bytes((g, g, g))
        elif ctype == 3:
            for x in range(w):
                i = line[x] * 3
                out[3 * x:3 * x + 3] = palette[i:i + 3]
        rgb.append(out)
    return w, h, rgb


def downsample(w, h, rgb, size):
    """Box filter to size x size (uses exact blocks when divisible, else
    area-weighted integer sampling)."""
    out = []
    for y in range(size):
        y0 = (y * h) // size
        y1 = max(y0 + 1, ((y + 1) * h) // size)
        row = []
        for x in range(size):
            x0 = (x * w) // size
            x1 = max(x0 + 1, ((x + 1) * w) // size)
            r = g = b = n = 0
            for yy in range(y0, y1):
                src = rgb[yy]
                for xx in range(x0, x1):
                    r += src[3 * xx]
                    g += src[3 * xx + 1]
                    b += src[3 * xx + 2]
                    n += 1
            row.append(((r + n // 2) // n, (g + n // 2) // n, (b + n // 2) // n))
        out.append(row)
    return out


def rgb565(r, g, b):
    # Round to 5/6/5 bits; the GPU expands with bit replication.
    return ((r * 31 + 127) // 255) << 11 | ((g * 63 + 127) // 255) << 5 | ((b * 31 + 127) // 255)


def main():
    ap = argparse.ArgumentParser(description="PNG to RGB565 C header (stdlib only)")
    ap.add_argument("png", help="input .png file")
    ap.add_argument("out", help="output .h file")
    ap.add_argument("--name", default="TEX", help="uppercase C symbol prefix")
    ap.add_argument("--size", type=int, default=128, help="output square texture size (default 128)")
    a = ap.parse_args()
    name = a.name.upper()
    if a.size < 2 or (a.size & (a.size - 1)) != 0:
        ap.error("--size must be a power of two")
    w, h, rgb = read_png(a.png)
    img = downsample(w, h, rgb, a.size)
    vals = [rgb565(r, g, b) for row in img for (r, g, b) in row]
    lines = []
    lines.append("// Generated by tools/tex_import.py from %s -- do not edit." % os.path.basename(a.png))
    lines.append("// source %dx%d RGB -> %dx%d box filtered, RGB565, row 0 = top" % (w, h, a.size, a.size))
    lines.append("#ifndef %s_H" % name)
    lines.append("#define %s_H" % name)
    lines.append("#include <stdint.h>")
    lines.append("#define %s_N %d" % (name, a.size))
    lines.append("static const uint16_t %s[%s_N*%s_N] = {" % (name, name, name))
    for i in range(0, len(vals), 16):
        lines.append("  " + ",".join("0x%04x" % v for v in vals[i:i + 16]) + ",")
    lines.append("};")
    lines.append("#endif")
    text = "\n".join(lines) + "\n"
    os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
    with open(a.out, "w", encoding="utf-8") as fh:
        fh.write(text)
    print("decoded %dx%d -> %dx%d RGB565, wrote %s (%d bytes)" % (w, h, a.size, a.size, a.out, len(text.encode())))


if __name__ == "__main__":
    main()
