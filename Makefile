VERILATOR ?= verilator
.PHONY: test
test:
	$(VERILATOR) --cc --exe --build -j 4 raster.sv test.cpp
	./obj_dir/Vraster
