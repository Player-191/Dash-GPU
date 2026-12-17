"""Compose host labels around unfiltered 4x simulator readback."""
import subprocess
from pathlib import Path

scenes = [
    ("Textured cube", "59DBFF", "Rotates 8 corners", "Samples six 32\u00b2 textures", "bilinear, perspective"),
    ("Low-poly car", "FFB356", "Builds body and tyres", "Depth-tests road, cabin", "and four wheels"),
    ("Character model", "59DBFF", "Swing joints in software", "Gouraud light across", "a 16-bit depth field"),
    ("Architecture", "FFB356", "Projects room and crate", "Brick, tiles and glass", "with perspective UV"),
    ("Transparent panes", "B395FF", "Sorts panes back to front", "Blends with 4-bit", "alpha over a checker wall"),
    ("Checkerboard test", "59DBFF", "Moves the camera", "Perspective-correct", "64\u00b2 checker floor"),
]
assert all(Path(f"frames/{i:03}.ppm").stat().st_size == 115215 for i in range(480))
filters = ["scale=960:640:flags=neighbor", "format=gbrp", "pad=1440:810:40:84:color=0x101522"]
def label(txt,x,y,size,color="F0F4FF",weight=""):
    font="/usr/share/fonts/truetype/dejavu/DejaVuSans"+weight+".ttf"
    filters.append(f"drawtext=fontfile={font}:text='{txt}':x={x}:y={y}:fontsize={size}:fontcolor=0x{color}"+when)
when=""
label("DASH-GPU   /   0.6",40,29,25,"F0F4FF","-Bold")
label("SIMULATED FRAMEBUFFER",696,32,20,"A4B3CB","Mono")
label("240 \u00d7 160    /    RGB565    /    4\u00d7 nearest neighbor",40,753,20,"A4B3CB","Mono")
label("20 fps playback",818,753,20,"A4B3CB","Mono")
for i,(title,color,host,line1,line2) in enumerate(scenes):
    when=f":enable='between(n,{80*i},{80*i+79})'"
    label(f"0{i+1}   /   06",1040,113,22,color,"Mono")
    label(title,1040,178,37,"F0F4FF","-Bold")
    label("HOST CPU",1040,308,20,color,"Mono")
    label(host,1040,350,25)
    label("DASH-GPU",1040,457,20,color,"Mono")
    label(line1,1040,499,25)
    label(line2,1040,535,25)
    for k in range(6):
        shade=color if k==i else "354059"
        filters.append(f"drawbox=x={1040+k*58}:y=687:w=50:h=6:color=0x{shade}:t=fill"+when)
subprocess.run(["ffmpeg","-loglevel","error","-y","-framerate","20","-i","frames/%03d.ppm",
                "-vf",",".join(filters),"-c:v","libx264","-preset","veryfast","-crf","13",
                "-pix_fmt","yuv420p","-movflags","+faststart","Dash-GPU-v0.6.mp4"],check=True)
