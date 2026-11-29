//! m2w-replay STREAM.jsonl OUT_DIR: replays a command stream on the native wgpu backend and writes each presented
//! frame as OUT_DIR/<name>.ppm, then prints counts and timings.
use std::io::Write;
use std::time::Instant;

fn main() {
    let a: Vec<String> = std::env::args().collect();
    if a.len() < 3 {
        eprintln!("usage: m2w-replay STREAM.jsonl OUT_DIR");
        std::process::exit(2);
    }
    let text = std::fs::read_to_string(&a[1]).unwrap_or_else(|e| panic!("{}: {e}", a[1]));
    let out = std::path::PathBuf::from(&a[2]);
    std::fs::create_dir_all(&out).unwrap();
    let t0 = Instant::now();
    let mut r = pollster::block_on(metal2webgpu::Replayer::new(wgpu::Backends::PRIMARY)).unwrap();
    let t_dev = t0.elapsed();
    let t1 = Instant::now();
    let mut failed = 0;
    for (n, line) in text.lines().enumerate() {
        if line.trim().is_empty() || line.starts_with('#') {
            continue;
        }
        let cmd: metal2webgpu::Cmd = match serde_json::from_str(line) {
            Ok(c) => c,
            Err(e) => {
                eprintln!("line {}: {e}", n + 1);
                failed += 1;
                continue;
            }
        };
        if let Err(e) = pollster::block_on(r.run(cmd)) {
            eprintln!("line {}: {e}", n + 1);
            failed += 1;
        }
    }
    let t_run = t1.elapsed();
    for f in &r.frames {
        let p = out.join(format!("{}.ppm", f.name));
        let mut file = std::fs::File::create(&p).unwrap();
        write!(file, "P6\n{} {}\n255\n", f.width, f.height).unwrap();
        let rgb: Vec<u8> = f.rgba.chunks_exact(4).flat_map(|p| [p[0], p[1], p[2]]).collect();
        file.write_all(&rgb).unwrap();
        println!("frame {} {}x{} -> {}", f.name, f.width, f.height, p.display());
    }
    println!(
        "{} commands, {} submits, {} failed; device {:.1} ms, replay {:.1} ms",
        r.commands,
        r.submits,
        failed,
        t_dev.as_secs_f64() * 1e3,
        t_run.as_secs_f64() * 1e3
    );
    if failed > 0 {
        std::process::exit(1);
    }
}
