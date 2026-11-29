// Device file for metal2vulkan --device: a Khronos profile with the named
// features removed, under the resident-table policy (Profile F: descriptors
// only), the shape a WebGPU target needs.
use metal2vulkan::device::{DeviceDescription, DevicePolicy};
fn main() {
    let a: Vec<String> = std::env::args().collect();
    let mut text = std::fs::read_to_string(&a[1]).unwrap();
    for f in &a[2..] {
        text = text.replace(&format!("\"{f}\": true"), &format!("\"{f}\": false"));
    }
    let desc = DeviceDescription::from_khronos_json(&text, None).expect("profile");
    let out = serde_json::json!({"description": desc, "policy": DevicePolicy::RESIDENT_TABLES});
    println!("{}", serde_json::to_string_pretty(&out).unwrap());
}
