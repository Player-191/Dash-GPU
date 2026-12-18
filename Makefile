VERILATOR ?= verilator
FLAGS = --cc --exe --build -j 4
.PHONY: test core frame test480 host-test xform-test shader-test clip-test
test: core frame test480 host-test xform-test shader-test clip-test test720
core:
	$(VERILATOR) $(FLAGS) --top-module raster raster.sv test.cpp
	./obj_dir/Vraster
frame:
	$(VERILATOR) $(FLAGS) --top-module gpu gpu.sv raster.sv xform.sv shader_core.sv clip.sv frame.cpp
	./obj_dir/Vgpu
test480:
	$(VERILATOR) $(FLAGS) --Mdir obj480 -GW=640 -GH=480 --top-module gpu gpu.sv raster.sv xform.sv shader_core.sv clip.sv res480.cpp
	./obj480/Vgpu
test720:
	$(VERILATOR) $(FLAGS) --Mdir obj720 -GW=1280 -GH=720 --top-module gpu gpu.sv raster.sv xform.sv shader_core.sv clip.sv -CFLAGS "-DDASH_W=1280 -DDASH_H=720" res480.cpp
	./obj720/Vgpu
host-test:
	$(VERILATOR) $(FLAGS) --Mdir obj_host --top-module dash_host gpu.sv raster.sv xform.sv shader_core.sv clip.sv host.sv host_test.cpp
	./obj_host/Vdash_host
shader-test:
	$(VERILATOR) $(FLAGS) --Mdir obj_sh --top-module gpu gpu.sv raster.sv xform.sv shader_core.sv clip.sv shader_test.cpp
	./obj_sh/Vgpu
clip-test:
	$(VERILATOR) $(FLAGS) --Mdir obj_clip --top-module gpu gpu.sv raster.sv xform.sv shader_core.sv clip.sv clip_test.cpp
	./obj_clip/Vgpu
xform-test:
	$(VERILATOR) $(FLAGS) --Mdir obj_xf --top-module gpu gpu.sv raster.sv xform.sv shader_core.sv clip.sv xform_test.cpp
	./obj_xf/Vgpu
bench:
	$(VERILATOR) $(FLAGS) --Mdir obj_bench --top-module gpu gpu.sv raster.sv xform.sv shader_core.sv clip.sv bench.cpp
	./obj_bench/Vgpu
YOSYS ?= yosys
.PHONY: synth
synth:
	$(YOSYS) -p 'read_verilog -sv raster.sv gpu.sv; synth -top gpu -run begin:fine; check -assert; stat'

.PHONY: stress map route
NEXTPNR ?= nextpnr-ecp5
SEED ?= 1
stress: core
	./obj_dir/Vraster 100000
host-map:
	$(YOSYS) -p 'read_verilog -sv raster.sv gpu.sv xform.sv shader_core.sv clip.sv host.sv; synth_ecp5 -top dash_host -json host.json; check -assert; stat'
host-route: host-map
	$(NEXTPNR) --85k --package CABGA381 --speed 6 --json host.json --freq 25 --seed $(SEED) --lpf-allow-unconstrained
map:
	$(YOSYS) -p 'read_verilog -sv raster.sv gpu.sv; synth_ecp5 -top gpu -json gpu.json; check -assert; stat'
route: map
	$(NEXTPNR) --85k --package CABGA381 --speed 6 --json gpu.json --freq 25 --seed $(SEED) --lpf-allow-unconstrained

RUSTC ?= rustc
.PHONY: rust-test
rust-test:
	mkdir -p obj_rust
	$(RUSTC) --edition=2021 --crate-type staticlib -C opt-level=2 -C panic=abort rust/driver.rs -o obj_rust/libdriver.a
	# Verilator lists the Rust archive only as a linker input. Force relinking.
	rm -f obj_rust/Vgpu
	$(VERILATOR) $(FLAGS) --Mdir obj_rust --top-module gpu gpu.sv raster.sv xform.sv shader_core.sv clip.sv rust/bridge.cpp $(abspath obj_rust/libdriver.a) -LDFLAGS "-ldl -lm"
	./obj_rust/Vgpu

.PHONY: rust-compare
rust-compare: rust-test
	DASH_COMPARE_FRAMES=obj_rust/cpp.rgb565 $(MAKE) test
	cmp obj_rust/cpp.rgb565 obj_rust/rust.rgb565
	sha256sum obj_rust/*.rgb565

.PHONY: demo
demo:
	mkdir -p frames
	$(VERILATOR) $(FLAGS) --Mdir obj_demo --top-module gpu gpu.sv raster.sv xform.sv shader_core.sv clip.sv frame.cpp -CFLAGS "-DDASH_DEMO"
	seq 0 5 | xargs -P 3 -n 1 ./obj_demo/Vgpu

.PHONY: demo7
demo7:
	mkdir -p frames
	$(VERILATOR) $(FLAGS) --Mdir obj_demo --top-module gpu gpu.sv raster.sv xform.sv shader_core.sv clip.sv frame.cpp -CFLAGS "-DDASH_DEMO"
	seq 6 8 | xargs -P 2 -n 1 ./obj_demo/Vgpu

.PHONY: demo10
demo10:
	mkdir -p frames
	$(VERILATOR) $(FLAGS) --Mdir obj_demo --top-module gpu gpu.sv raster.sv xform.sv shader_core.sv clip.sv frame.cpp -CFLAGS "-DDASH_DEMO"
	./obj_demo/Vgpu 10

.PHONY: demo11
demo11:
	mkdir -p frames
	$(VERILATOR) $(FLAGS) --Mdir obj_demo --top-module gpu gpu.sv raster.sv xform.sv shader_core.sv clip.sv frame.cpp -CFLAGS "-DDASH_DEMO"
	./obj_demo/Vgpu 11
