"""Compose host labels around the v0.7 development demo frames (scenes 6-8)."""
import subprocess
from pathlib import Path

base = 480
scenes = [
    ("4,608-triangle torus", "59DBFF", "Builds 96 x 24 quads", "Bilinear stripes, perspective UV", "16-bit depth, flat lighting"),
    ("Overdraw stress", "FFB356", "Draws 20 textured layers", "19 farther layers rejected", "by early depth test"),
    ("Nine animated cubes", "B395FF", "Animates 9 objects", "108 triangles, bilinear", "over a checker floor"),
]
assert all(Path(f"frames/{base+80*i+n:03}.ppm").stat().st_size == 115215 for i in range(3) for n in range(80))
filters = ["scale=960:640:flags=neighbor", "format=gbrp", "pad=1440:810:40:84:color=0x101522"]
def label(txt,x,y,size,color="F0F4FF",weight=""):
    font="/usr/share/fonts/truetype/dejavu/DejaVuSans"+weight+".ttf"
    filters.append(f"drawtext=fontfile={font}:text='{txt}':x={x}:y={y}:fontsize={size}:fontcolor=0x{color}"+when)
when=""
label("DASH-GPU   /   0.7-dev",40,29,25,"F0F4FF","-Bold")
label("SIMULATED FRAMEBUFFER",696,32,20,"A4B3CB","Mono")
label("240 \u00d7 160    /    RGB565    /    4\u00d7 nearest neighbor",40,753,20,"A4B3CB","Mono")
label("20 fps playback",818,753,20,"A4B3CB","Mono")
for i,(title,color,host,line1,line2) in enumerate(scenes):
    when=f":enable='between(n,{80*i},{80*i+79})'"
    label(f"0{i+1}   /   03",1040,113,22,color,"Mono")
    label(title,1040,178,37,"F0F4FF","-Bold")
    label("HOST CPU",1040,308,20,color,"Mono")
    label(host,1040,350,25)
    label("DASH-GPU",1040,457,20,color,"Mono")
    label(line1,1040,499,25)
    label(line2,1040,535,25)
    for k in range(3):
        shade=color if k==i else "354059"
        filters.append(f"drawbox=x={1040+k*58}:y=687:w=50:h=6:color=0x{shade}:t=fill"+when)
subprocess.run(["ffmpeg","-loglevel","error","-y","-framerate","20","-start_number",str(base),
                "-i","frames/%03d.ppm","-frames:v","240",
                "-vf",",".join(filters),"-c:v","libx264","-preset","veryfast","-crf","13",
                "-pix_fmt","yuv420p","-movflags","+faststart","Dash-GPU-v0.7.mp4"],check=True)
