"""Compose host labels around the v0.7-dev courtyard showcase frames (scene 9)."""
import subprocess
from pathlib import Path

base = 720
assert all(Path(f"frames/{base+n:03}.ppm").stat().st_size == 115215 for n in range(80))
filters = ["scale=960:640:flags=neighbor", "format=gbrp", "pad=1440:810:40:84:color=0x101522"]
def label(txt,x,y,size,color="F0F4FF",weight=""):
    font="/usr/share/fonts/truetype/dejavu/DejaVuSans"+weight+".ttf"
    filters.append(f"drawtext=fontfile={font}:text='{txt}':x={x}:y={y}:fontsize={size}:fontcolor=0x{color}")
label("DASH-GPU   /   0.7-dev",40,29,25,"F0F4FF","-Bold")
label("SIMULATED FRAMEBUFFER",696,32,20,"A4B3CB","Mono")
label("240 \u00d7 160    /    RGB565    /    4\u00d7 nearest neighbor",40,753,20,"A4B3CB","Mono")
label("20 fps playback",818,753,20,"A4B3CB","Mono")
label("SHOWCASE",1040,113,22,"FFB356","Mono")
label("Courtyard",1040,178,37,"F0F4FF","-Bold")
label("HOST CPU",1040,308,20,"FFB356","Mono")
label("Projects ~2,700 triangles",1040,350,25)
label("DASH-GPU",1040,457,20,"FFB356","Mono")
label("Perspective UV, bilinear,",1040,499,25)
label("4-bit alpha, 16-bit depth",1040,535,25)
for k in range(3):
    filters.append(f"drawbox=x={1040+k*58}:y=687:w=50:h=6:color=0x{('FFB356' if k==1 else '354059')}:t=fill")
subprocess.run(["ffmpeg","-loglevel","error","-y","-framerate","20","-start_number",str(base),
                "-i","frames/%03d.ppm","-frames:v","80",
                "-vf",",".join(filters),"-c:v","libx264","-preset","veryfast","-crf","13",
                "-pix_fmt","yuv420p","-movflags","+faststart","Dash-GPU-v0.7-showcase.mp4"],check=True)
