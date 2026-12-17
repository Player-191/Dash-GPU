#include "Vgpu.h"
#include <cstdint>

static Vgpu gpu;

// The single-threaded Rust driver owns sequencing and timeouts.
extern "C" void set_command(uint32_t color, const uint8_t *v) {
    gpu.color = color;
    gpu.ax = v[0]; gpu.ay = v[1]; gpu.depth = v[2]; gpu.light_a = v[3];
    gpu.bx = v[4]; gpu.by = v[5]; gpu.depth_b = v[6]; gpu.light_b = v[7];
    gpu.cx = v[8]; gpu.cy = v[9]; gpu.depth_c = v[10]; gpu.light_c = v[11];
    gpu.smooth_en = 1;
}

extern "C" uint32_t cycle_gpu(uint8_t flags, uint8_t x, uint8_t y) {
    gpu.reset = flags & 1;
    gpu.start = (flags >> 1) & 1;
    gpu.clear = (flags >> 2) & 1;
    gpu.read_x = x;
    gpu.read_y = y;
    gpu.clk = 1; gpu.eval();
    gpu.clk = 0; gpu.eval();
    return gpu.read_pixel | (uint32_t(gpu.busy) << 16) | (uint32_t(gpu.done) << 17);
}

extern "C" void rust_run();
int main() {
    rust_run();
    gpu.final();
}
