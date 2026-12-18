#!/usr/bin/env python3
"""Texture-cache replay model for Dash-GPU v1.x (ESTIMATES, deterministic replay).
Two replays of the v0.7 bench rectangle (2 right triangles, 200x120 px, 32x32 repeat texture,
u = v = 0..32 texels, bilinear, quad-major raster order):
  1. per-pixel: line lookups, register-buffer hit rate, backing cache, memory lines
  2. per-quad:  2x2 quads sharing 4 line registers (the v1 tex_fetch organisation)
Also checks the DDA floor-division identity used by dda16.
Run: python3 cache_model.py
"""
import math, random

TEX = 32  # 32x32 texture, repeat wrap (bench: tex_log2=5, tex_wrap=1)

def inside(tri, x, y):
    (ax, ay), (bx, by), (cx, cy) = tri
    e0 = (bx-ax)*(y-ay)-(by-ay)*(x-ax)
    e1 = (cx-bx)*(y-by)-(cy-by)*(x-bx)
    e2 = (ax-cx)*(y-cy)-(ay-cy)*(x-cx)
    return (e0 >= 0 and e1 >= 0 and e2 >= 0) or (e0 <= 0 and e1 <= 0 and e2 <= 0)

TRIS = [((0,0),(200,0),(200,120)), ((0,0),(200,120),(0,120))]

def pixels(texspan=32.0):
    pts=[]
    for tri in TRIS:
        xs=[p[0] for p in tri]; ys=[p[1] for p in tri]
        for y in range(min(ys),max(ys)):
            for x in range(min(xs),max(xs)):
                if inside(tri, x+0.5, y+0.5):
                    pts.append((x,y,texspan*x/200.0,texspan*y/120.0))
    return pts

def quads(texspan=32.0):
    qs=[]
    for tri in TRIS:
        xs=[p[0] for p in tri]; ys=[p[1] for p in tri]
        for qy in range(min(ys)//2, (max(ys)+1)//2):
            for qx in range(min(xs)//2, (max(xs)+1)//2):
                gh=[]
                for dy in (0,1):
                    for dx in (0,1):
                        x=qx*2+dx; y=qy*2+dy
                        if x<min(xs) or x>=max(xs) or y<min(ys) or y>=max(ys): continue
                        if inside(tri, x+0.5, y+0.5):
                            gh.append((x,y,texspan*x/200.0,texspan*y/120.0))
                if gh: qs.append(gh)
    return qs

def bilerp_texels(u, v):
    u256=int(math.floor(u*256.0)); v256=int(math.floor(v*256.0))
    u0=(u256>>8)&(TEX-1); u1=(u0+1)&(TEX-1)
    v0=(v256>>8)&(TEX-1); v1=(v0+1)&(TEX-1)
    return u0,u1,v0,v1

class LineCache:
    def __init__(self, line=8, entries=32, assoc_regs=4):
        self.line=line; self.entries=entries; self.assoc=assoc_regs
        self.regs=[]; self.tags=[None]*entries
        self.lookups=0; self.reg_hits=0; self.cache_hits=0; self.fetches=0
    def la(self,u,v): return (v % TEX)*(TEX//self.line) + ((u % TEX)//self.line)
    def access(self,u,v):
        a=self.la(u,v); self.lookups+=1
        if a in self.regs:
            self.reg_hits+=1; self.regs.remove(a); self.regs.append(a); return
        idx=a % self.entries
        if self.tags[idx]==a: self.cache_hits+=1
        else: self.tags[idx]=a; self.fetches+=1
        self.regs.append(a)
        if len(self.regs)>self.assoc: self.regs.pop(0)

def replay_px(pts, cache, label):
    for (x,y,u,v) in pts:
        u0,u1,v0,v1=bilerp_texels(u,v)
        seen=set()
        for (uu,vv) in ((u0,v0),(u1,v0),(u0,v1),(u1,v1)):
            k=cache.la(uu,vv)
            if k in seen: continue
            seen.add(k); cache.access(uu,vv)
    n=len(pts)
    print(f"  {label:44s} px={n:6d} lookups/px={cache.lookups/n:4.2f} "
          f"reg_hit={100*cache.reg_hits/cache.lookups:5.1f}% "
          f"cache_hit={100*cache.cache_hits/cache.lookups:5.1f}% "
          f"mem_lines/px={cache.fetches/n:5.3f} lines={cache.fetches}")

def replay_quad(qs, nregs=4, entries=64, line=8, label=""):
    regs=[]; tags=[None]*entries
    fills=0; memlines=0; look=0; hits=0; pxn=0
    def la(u,v): return (v % TEX)*(TEX//line) + ((u % TEX)//line)
    for gh in qs:
        need=set()
        for (x,y,u,v) in gh:
            pxn+=1
            u0,u1,v0,v1=bilerp_texels(u,v)
            need.add(la(u0,v0)); need.add(la(u1,v0)); need.add(la(u0,v1)); need.add(la(u1,v1))
        for a in sorted(need):
            look+=1
            if a in regs:
                hits+=1; regs.remove(a); regs.append(a)
            else:
                fills+=1
                idx=a % entries
                if tags[idx]!=a: tags[idx]=a; memlines+=1
                regs.append(a)
                if len(regs)>nregs: regs.pop(0)
    print(f"  {label:44s} quads={len(qs):5d} px={pxn:6d} lookups/quad={look/len(qs):4.2f} "
          f"fills/quad={fills/len(qs):4.2f} ({fills/pxn:4.3f}/px) reg_hit={100*hits/look:5.1f}% "
          f"mem_lines={memlines} ({memlines/pxn:5.3f}/px)")

if __name__ == "__main__":
    print("=== 1. per-pixel replay: bench rect 200x120, 32x32 repeat, u=v=0..32 texels (1:1) ===")
    pts=pixels()
    print(f"  covered pixels = {len(pts)}")
    replay_px(pts, LineCache(line=8, entries=32, assoc_regs=4), "8-texel line, 32-entry DM, 4 regs")
    replay_px(pts, LineCache(line=8, entries=32, assoc_regs=2), "8-texel line, 32-entry DM, 2 regs")
    replay_px(pts, LineCache(line=4, entries=32, assoc_regs=4), "4-texel line, 32-entry DM, 4 regs")
    replay_px(pts, LineCache(line=8, entries=16, assoc_regs=4), "8-texel line, 16-entry DM, 4 regs")

    print()
    print("=== 2. quad replay: 2x2 quads sharing 4 line registers, 64-entry DM backing ===")
    replay_quad(quads(32.0), label="1:1 texel/px")
    replay_quad(quads(8.0),  label="2 texel/px (magnified 16x16 px)")
    replay_quad(quads(64.0), label="0.5 texel/px (minified)")
    replay_quad(quads(128.0),label="0.25 texel/px (minified 4x)")

    print()
    print("=== 3. sanity: incremental (DDA) floor division is bit-exact vs floor(N/area2) ===")
    random.seed(1); ok=True
    for _ in range(200000):
        area=random.randint(1,1<<22); N0=random.randint(0,(1<<37)-1); dx=random.randint(-(1<<36),1<<36)
        q,r=divmod(N0,area); k,d=divmod(dx,area)
        q2,r2=q+k, r+d
        if r2>=area: q2+=1; r2-=area
        N=N0+dx
        if N>=0 and (q2,r2)!=divmod(N,area): ok=False; break
    print("  DDA identity holds for 200000 random cases:", ok)
    print("  (k,d = divmod(dx,area) are precomputed once per triangle per attribute per axis)")
