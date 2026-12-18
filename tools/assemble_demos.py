#!/usr/bin/env python3
"""Reassemble demo videos from the base64 chunk files committed under demos/."""
import base64, glob, os, sys
here = os.path.dirname(os.path.abspath(__file__))
root = os.path.dirname(here)
out = os.path.join(root, "demos")
for vid in ("Dash-GPU-v0.7.mp4", "Dash-GPU-v0.7-showcase.mp4", "Dash-GPU-v0.8.mp4"):
    parts = sorted(glob.glob(os.path.join(out, vid + ".b64.*")))
    if not parts:
        continue
    data = b"".join(base64.b64decode(open(p, "rb").read()) for p in parts)
    dst = os.path.join(root, vid)
    open(dst, "wb").write(data)
    print("wrote", dst, len(data), "bytes")
