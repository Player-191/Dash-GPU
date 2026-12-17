"""Compose host labels around unfiltered 4x simulator readback."""
import subprocess
from pathlib import Path

scenes = [
    ("Ringed planet", "59DBFF", "Lights sphere vertices", "Blends brightness", "across each triangle"),
    ("Cube rotation", "FFB356", "Rotates eight corners", "Draws twelve triangles", "and hides back faces"),
    ("Crossing planes", "59DBFF", "Tilts two surfaces", "Keeps the closer", "surface at each pixel"),
    ("Wave mesh", "59DBFF", "Moves a grid of vertices", "Shades and depth-tests", "1,024 triangles"),
    ("Sunset sail", "FFB356", "Moves the boat", "Layers flat colors", "in draw order"),
    ("Spinning torus", "B395FF", "Rotates a lit mesh", "Resolves overlapping", "curves using depth"),
]
assert all(Path(f"frames/{i:03}.ppm").stat().st_size == 115215 for i in range(480))
filters = ["scale=960:640:flags=neighbor", "format=gbrp", "pad=1440:810:40:84:color=0x101522"]
def label(txt,x,y,size,color="F0F4FF",weight=""):
    font="/usr/share/fonts/truetype/dejavu/DejaVuSans"+weight+".ttf"
    filters.append(f"drawtext=fontfile={font}:text='{txt}':x={x}:y={y}:fontsize={size}:fontcolor=0x{color}"+when)
when=""
label("DASH-GPU   /   0.5",40,29,25,"F0F4FF","-Bold")
label("SIMULATED FRAMEBUFFER",696,32,20,"A4B3CB","Mono")
label("240 × 160    /    RGB565    /    4× nearest neighbor",40,753,20,"A4B3CB","Mono")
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
                "-pix_fmt","yuv420p","-movflags","+faststart","Dash-GPU-v0.5.mp4"],check=True)
