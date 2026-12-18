#!/usr/bin/env python3
"""Dash-GPU v1.x performance model.  *** ALL OUTPUTS ARE ANALYTIC ESTIMATES ***
Calibrated to evidence/v0.7/perf.txt; see docs/v1_perf_plan.md section 10.
Run: python3 perf_model.py
"""
# ---------------------------------------------------------------- baseline (measured)
M = {  # measured v0.7 @ 35.65 MHz, 240x160 (evidence/v0.7/perf.txt)
 "clear":            dict(cyc=38401, px=38400),
 "untext_rect":      dict(cyc=48087, px=24000),
 "nearest_rect":     dict(cyc=48087, px=24000),
 "bilinear_rect":    dict(cyc=291726, px=24000),
 "bilinear_dead":    dict(cyc=65831, px=24000),
 "small4x4_untext":  dict(cyc=60000, tris=1000, px=8000),
 "small4x4_bilinear":dict(cyc=77340, tris=1000, px=8000),
}
F_MHZ = 35.65
print("=== A. measured v0.7 baseline @ 35.65 MHz ===")
for k,v in M.items():
    if 'tris' in v:
        print(f"  {k:20s} {v['cyc']:7d} cyc  {v['cyc']/v['tris']:6.1f} cyc/tri  "
              f"{F_MHZ*1e6/(v['cyc']/v['tris'])/1e6:6.2f} Mtris/s  "
              f"{F_MHZ*1e6/(v['cyc']/v['px'])/1e6:6.2f} Mpx/s covered")
    else:
        print(f"  {k:20s} {v['cyc']:7d} cyc  {v['cyc']/v['px']:6.3f} cyc/px  "
              f"{F_MHZ*1e6/(v['cyc']/v['px'])/1e6:6.2f} Mpx/s")

# ---------------------------------------------------------------- v1.x configs
# LANES = fragment lanes = pixels/clk at full quad coverage (lane = quad position)
# Q     = quads issued per clock (= LANES/4); candidate rate = 4*Q per clock
# span  = conservative span skipping (P8): only quads inside the row span are visited
CFG = {
 "v1.0-rc  N=4 Q=1 @100MHz"        : dict(N=4, Q=1, f=100),
 "v1.0-rc  N=4 Q=1 @85MHz"         : dict(N=4, Q=1, f=85),
 "v1.0     N=4 Q=1 +span @100MHz"  : dict(N=4, Q=1, f=100, span=True),
 "v1.0     N=4 Q=1 +span @85MHz"   : dict(N=4, Q=1, f=85, span=True),
 "alt      N=8 Q=2 @80MHz"         : dict(N=8, Q=2, f=80),
 "alt      N=8 Q=2 @100MHz (stretch)": dict(N=8, Q=2, f=100),
}
SPAN_EFF = 0.95   # covered / candidates after span skipping (est., 45-degree edges)
WL = {
 "W1 bench rect 200x120 bilinear (2 tris, rho=.5)": (2, 48000, 24000, True, 28),
 "W2 240x160 frame bilinear       (2 tris, rho=.5)": (2, 76800, 38400, True, 40),
 "W3 240x160 dense 1:1            (rho=1)": (2, 38400, 38400, True, 40),
 "W4 1000 x 4x4 tris untextured   (rho=.5)": (1000, 16000, 8000, False, 2),
 "W5 20-layer overdraw bilinear   (19 fail)": (40, 960000, 480000, True, 28),
}
def frontend_per_tri(tiles, xform="none"):
    fx = {"none":0, "fixed":38, "vsh44":57}[xform]
    return 4 + 2 + 3*max(tiles-1,0) + fx
def cycles(N, Q, ntri, bbox, cov, bil, tiles, span=False):
    quad_steps = min(bbox/4.0, cov/4.0/SPAN_EFF) if span else (bbox/4.0)
    rast = quad_steps/float(Q)
    lane = cov/float(N)
    fe = ntri*frontend_per_tri(tiles)
    return max(rast, lane) + fe, rast, lane, fe

print()
print("=== B. v1.x estimate: cycles / covered pixel, px/clk, Mpx/s ===")
print(f"{'workload':48s} {'config':32s} {'cyc/px':>7s} {'px/clk':>6s} {'Mpx/s':>7s} {'lim':>6s}")
for wn,(nt,bb,cov,bil,tl) in WL.items():
    for cn,c in CFG.items():
        cyc,r,l,fe = cycles(c['N'], c['Q'], nt, bb, cov, bil, tl, span=c.get('span',False))
        pc = cov/cyc
        print(f"{wn[:48]:48s} {cn[:32]:32s} {cyc/cov:7.3f} {pc:6.2f} {pc*c['f']:7.1f} "
              f"{('raster' if r>l else 'lanes'):>6s}")
    print()

print("=== C. triangle rate (1000 small 4x4 tris, untextured, rho=0.5) ===")
for cn,c in CFG.items():
    for xf in ("none","fixed","vsh44"):
        cyc = max(16000/(4*c['Q']), 8000/c['N']) + 1000*frontend_per_tri(2, xf)
        cyc_tri = cyc/1000
        print(f"  {cn:34s} xform={xf:6s} {cyc_tri:6.1f} cyc/tri  {c['f']*1e6/cyc_tri/1e6:6.2f} Mtris/s")
print("  (v0.7 measured: 60 cyc/tri = 0.594 Mtris/s @35.65 MHz; v0.8 xform fixed path ~90 cyc/tri, vsh44 ~216 cyc/tri)")

print()
print("=== D. texel fetch rate (bilinear, 4 texels/px) ===")
for cn,c in CFG.items():
    print(f"  {cn:34s} peak {c['N']} px/clk -> {4*c['N']*c['f']/1000:6.2f} G texel reads/s from cache "
          f"(Pinedra: 0.80 G/s)")
print("  cache replay: 0.007 memory lines/px (8-texel lines) = 0.056 texels/px, 98.6% texels on chip")

print()
print("=== E. resource estimates vs LFE5U-85F (83,640 LUT4/FF, 208 DP16KD, 156 MULT18X18D) ===")
RES = {
 "v0.7 measured (1 lane, full FB+Z on chip)": dict(ff=6474, lut=10135, dsp=71, bram=76),
 "v0.8 (unmapped: +2 scalar shader cores + clip)": dict(ff=9500, lut=17000, dsp=90, bram=80),
 "v1.0-rc  N=4, TBR, ext FB, no span": dict(ff=21000, lut=20000, dsp=84, bram=42),
 "v1.0     N=4, TBR, ext FB, +span seed": dict(ff=22500, lut=21500, dsp=94, bram=42),
 "v1.0 on-chip 4-bank FB variant (240x160)": dict(ff=21000, lut=20000, dsp=84, bram=176),
 "alt      N=8, TBR, ext FB": dict(ff=38000, lut=36000, dsp=124, bram=60),
}
for k,v in RES.items():
    print(f"  {k:48s} FF {v['ff']:6d} ({100*v['ff']/83640:4.1f}%)  LUT {v['lut']:6d} ({100*v['lut']/83640:4.1f}%)"
          f"  DSP {v['dsp']:3d} ({100*v['dsp']/156:4.0f}%)  DP16KD {v['bram']:3d} ({100*v['bram']/208:4.1f}%)")
print("  (Pinedra core 1.6.2: 41,305/41,910 Cyclone V ALMs, 112/112 DSP, 553/553 RAM blocks ~5.7 Mb)")
