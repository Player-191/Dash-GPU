VERILATOR ?= verilator
FLAGS = --cc --exe --build -j 4
.PHONY: test core frame
test: core frame
core:
	$(VERILATOR) $(FLAGS) --top-module raster raster.sv test.cpp
	./obj_dir/Vraster
frame:
	$(VERILATOR) $(FLAGS) --top-module gpu gpu.sv raster.sv frame.cpp
	./obj_dir/Vgpu
YOSYS ?= yosys
.PHONY: synth
synth:
	$(YOSYS) -p 'read_verilog -sv raster.sv gpu.sv; synth -top gpu -run begin:fine; check -assert; stat'

.PHONY: stress map route
NEXTPNR ?= nextpnr-ecp5
SEED ?= 1
stress: core
	./obj_dir/Vraster 100000
map:
	$(YOSYS) -p 'read_verilog -sv raster.sv gpu.sv; synth_ecp5 -top gpu -json gpu.json; check -assert; stat'
route: map
	$(NEXTPNR) --85k --package CABGA381 --speed 6 --json gpu.json --freq 25 --seed $(SEED) --lpf-allow-unconstrained
