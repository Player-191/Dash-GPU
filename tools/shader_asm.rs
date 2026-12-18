// Dash-GPU v0.8 shader assembler (standalone Rust, no crates).
// Usage: shader_asm <program.s>  -> prints one 24-bit hex instruction per line.
// Syntax per line: OP rd, ra, rb, rc   (registers r0..r31 or uniforms u0..u19)
// u0..u3 map to r4..r7 and u4..u19 map to r16..r31 (host-writable uniforms).
// Ops: nop mov add sub mul mad min max halt. Comments start with ';' or '#'.
use std::env;
use std::fs;

fn reg(tok: &str) -> u32 {
    let t = tok.trim().trim_end_matches(',');
    let (kind, num) = t.split_at(1);
    let n: u32 = num.parse().unwrap_or_else(|_| { eprintln!("bad register '{}'", tok); std::process::exit(1); });
    match kind {
        "r" if n < 32 => n,
        "u" if n < 20 => if n < 4 { 4 + n } else { 12 + n },
        _ => { eprintln!("bad register '{}'", tok); std::process::exit(1); }
    }
}

fn main() {
    let args: Vec<String> = env::args().collect();
    if args.len() != 2 {
        eprintln!("usage: shader_asm <program.s>");
        std::process::exit(2);
    }
    let src = fs::read_to_string(&args[1]).expect("read program");
    let mut n = 0usize;
    for (lineno, raw) in src.lines().enumerate() {
        let line = raw.split(';').next().unwrap().split('#').next().unwrap().trim().to_lowercase();
        if line.is_empty() { continue; }
        let mut it = line.split_whitespace();
        let op_name = it.next().unwrap();
        let ops: Vec<&str> = it.collect();
        let op: u32 = match op_name {
            "nop" => 0, "mov" => 1, "add" => 2, "sub" => 3, "mul" => 4,
            "mad" => 5, "min" => 6, "max" => 7, "halt" => 8,
            _ => { eprintln!("line {}: unknown op '{}'", lineno + 1, op_name); std::process::exit(1); }
        };
        let need = if op == 8 || op == 0 { 0 } else if op == 1 { 2 } else if op == 5 { 4 } else { 3 };
        if ops.len() != need {
            eprintln!("line {}: {} needs {} operands", lineno + 1, op_name, need);
            std::process::exit(1);
        }
        let rd = if need >= 1 { reg(ops[0]) } else { 0 };
        let ra = if need >= 2 { reg(ops[1]) } else { 0 };
        let rb = if need >= 3 { reg(ops[2]) } else { 0 };
        let rc = if need >= 4 { reg(ops[3]) } else { 0 };
        let word = (op << 20) | (rd << 15) | (ra << 10) | (rb << 5) | rc;
        println!("{:06x}", word);
        n += 1;
    }
    eprintln!("{} instructions", n);
}
