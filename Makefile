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
