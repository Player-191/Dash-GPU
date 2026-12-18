# v0.8 review reproduction notes

All paths are relative to the copied repo `/workspace/swarm/review/repo` unless
noted. No source file in the repo was modified.

## Fresh Verilator module builds (used for clip/shader evidence)

```sh
# clip, default 240x160
cd /workspace/swarm/review/repro
verilator-cli --cc --exe --build -j 2 --Mdir obj_clip_adv --top-module clip \
  /workspace/swarm/review/repo/clip.sv clip_adv.cpp
./obj_clip_adv/Vclip 0 0 4096 -273 137 -4096 200 80 4096 \
  0 0 255 255 0 255 65535 255 65535 65535 0 0 255 0 0      # F3 attr wrap
./obj_clip_adv/Vclip 7283 -30705 256 -18196 26380 256 230 -126 256  # 12 tris

# clip, 1280x720 (F2 projection wrap)
verilator-cli --cc --exe --build -j 2 --Mdir obj_clip1280 -GW=1280 -GH=720 \
  --top-module clip /workspace/swarm/review/repo/clip.sv clip_adv.cpp
./obj_clip1280/Vclip 6710710 -200 256 6710910 0 256 6711100 200 256 1

# shader_core hazards (F4/F5/F6)
verilator-cli --cc --exe --build -j 2 --Mdir obj_shader_adv \
  --top-module shader_core /workspace/swarm/review/repo/shader_core.sv shader_adv.cpp
./obj_shader_adv/Vshader_core
```

The `obj_clip1280` capture above came from the pre-attribute-dump version of
`clip_adv.cpp`; current source still accepts 9 coordinates and prints the
same `ntri=1`.

## GPU / host / raster tests linked against the copy's Verilated models

The copy contains Verilated model libraries under `obj_sh`, `obj720`,
`obj_host` and `obj_dir`. Build the test executables with the same flags
Verilator uses:

```sh
c++ -std=c++20 -O2 -I repo/obj_sh -I /usr/local/lib/python3.11/dist-packages/verilator/include \
  -I /usr/local/lib/python3.11/dist-packages/verilator/include/vltstd \
  gpu_adv.cpp repo/obj_sh/Vgpu__ALL.a repo/obj_sh/verilated.o \
  repo/obj_sh/verilated_threads.o -lpthread -o gpu_adv
```

Use the same command with `gpu720_wrap.cpp` + `obj720`, `host_adv.cpp` +
`obj_host/Vdash_host__ALL.a` (top name `Vdash_host`), and
`raster_adv.cpp` + `obj_dir/Vraster__ALL.a`. The `obj720` library was
rebuilt fresh by `make test` during this review and the 1280x720 wrap result
did not change.

For a clean clone without `obj_*` directories, first run
`make shader-test test720 host-test` in the repo copy (or compile the GPU
model with `verilator-cli --cc --exe --build -Mdir ... --top-module gpu gpu.sv
raster.sv xform.sv shader_core.sv clip.sv your_test.cpp`).

## Captured output

`results.txt` contains the commands' outputs; `baseline_test.txt` contains
the clean `make test VERILATOR=verilator-cli` PASS/EXIT summary.
