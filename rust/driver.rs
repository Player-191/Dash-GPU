// Single-threaded driver for the v0.5 Verilated model.
extern "C" {
    fn set_command(color: u32, vertices: *const u8);
    fn cycle_gpu(flags: u8, x: u8, y: u8) -> u32;
}

const RESET: u8 = 1;
const START: u8 = 2;
const CLEAR: u8 = 4;
const BUSY: u32 = 1 << 16;
const DONE: u32 = 1 << 17;
const BLUE: u32 = 0x308bff;
const ORANGE: u32 = 0xff8931;

struct Gpu;

impl Gpu {
    fn tick(&mut self, flags: u8, x: u8, y: u8) -> u32 {
        // SAFETY: the bridge calls rust_run once with an initialized model.
        // This driver makes all model calls serially on that same thread.
        unsafe { cycle_gpu(flags, x, y) }
    }

    fn issue(&mut self, flags: u8, color: u32, vertices: [[u8; 4]; 3]) {
        // SAFETY: nested arrays contain 12 contiguous bytes. The bridge
        // copies all inputs immediately and retains no pointer.
        unsafe { set_command(color, vertices.as_ptr().cast()) };
        self.tick(START | flags, 0, 0);
        for _ in 0..70_000 {
            let state = self.tick(0, 0, 0);
            if state & DONE != 0 {
                assert_eq!(state & BUSY, 0, "early completion");
                return;
            }
            assert_ne!(state & BUSY, 0, "command dropped");
        }
        panic!("GPU timed out");
    }
}

fn expected(x: u32, y: u32, last_blue: bool) -> u16 {
    if x + y >= 254 {
        return 0;
    }
    let light = ((2*x+1)*255 + (2*y+1)*120) / 510;
    let color = if x > 127 || (x == 127 && last_blue) { BLUE } else { ORANGE };
    let channel = |shift: u32| (((color >> shift) & 255) * light + 127) / 255;
    ((channel(16) >> 3) << 11 | (channel(8) >> 2) << 5 | (channel(0) >> 3)) as u16
}

#[no_mangle]
pub extern "C" fn rust_run() {
    let mut gpu = Gpu;
    gpu.tick(RESET, 0, 0);
    let mut pixels = Vec::with_capacity(4 * 240 * 160 * 2);
    for order in 0..4 {
        gpu.issue(CLEAR, 0, [[0; 4]; 3]);
        for draw in 0..2 {
            let blue = (order ^ draw) & 1 != 0;
            let z = if blue { 255 } else { 0 };
            // Each vertex carries x, y, depth and light.
            let mut v = [[0, 0, z, 0], [255, 0, 255-z, 255], [0, 255, z, 120]];
            if order & 2 != 0 {
                v.swap(1, 2);
            }
            gpu.issue(0, if blue { BLUE } else { ORANGE }, v);
        }
        for y in 0..160 {
            for x in 0..240 {
                let pixel = gpu.tick(0, x, y) as u16;
                assert_eq!(pixel, expected(x.into(), y.into(), order & 1 == 0),
                           "order {order} pixel ({x},{y})");
                pixels.extend_from_slice(&pixel.to_le_bytes());
            }
        }
    }
    std::fs::write("obj_rust/rust.rgb565", &pixels).expect("write Rust frames");
    println!("PASS Rust crossing test: {} pixels", pixels.len()/2);
}
