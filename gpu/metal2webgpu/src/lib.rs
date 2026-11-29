//! metal2webgpu: the host side of the guest Metal fast path. A guest Metal driver records what its command buffers
//! do as a stream of commands (this crate's wire protocol, [`Cmd`]); the host replays them on one wgpu device: the
//! native backend under Node or on a Mac (Metal there), WebGPU in the browser (this crate built for wasm32).
//!
//! Shaders arrive as WGSL, already translated from AIR (the guest registers each AIR module; the translator, e.g.
//! AirWgsl, runs on the host per pipeline). The protocol is resource-id based, like Metal's object model: the guest
//! names every buffer, texture, sampler, shader module, pipeline and bind group with an id, and commands refer to
//! ids. Prototype encoding: one JSON object per line, blobs as hex. The production encoding is binary over shared
//! memory rings (docs/metal2webgpu.md).

use serde::Deserialize;
use std::collections::HashMap;

/// One command of the stream.
#[derive(Debug, Deserialize)]
#[serde(tag = "op", rename_all = "snake_case")]
pub enum Cmd {
    /// A buffer (`MTLBuffer`): usable as vertex/index/uniform/storage and copy source/destination.
    Buffer { id: u32, size: u64, #[serde(default)] data: Option<String> },
    /// Write bytes into a buffer (a shared-storage buffer's dirty range, sent at commit).
    WriteBuffer { id: u32, offset: u64, data: String },
    /// A 2D texture (`MTLTexture`), optionally with initial texels (rows tightly packed).
    Texture { id: u32, width: u32, height: u32, format: String, #[serde(default)] data: Option<String> },
    /// A sampler (`MTLSamplerState`, or a constant sampler the translator lifted out of a shader).
    Sampler {
        id: u32,
        #[serde(default)]
        mag: Filter,
        #[serde(default)]
        min: Filter,
        #[serde(default)]
        address: Address,
    },
    /// A shader module: WGSL, with bind group numbers remapped (`group_remap`: from -> to) when a pipeline's stages
    /// were translated on their own and both use the same group.
    Shader { id: u32, wgsl: String, #[serde(default)] group_remap: HashMap<String, u32> },
    /// A render pipeline (`MTLRenderPipelineState`); its layout comes from the shaders.
    RenderPipeline {
        id: u32,
        vs: Stage,
        fs: Stage,
        format: String,
        #[serde(default)]
        topology: Topology,
        #[serde(default)]
        blend: bool,
    },
    /// A bind group for group `group` of pipeline `pipeline`.
    BindGroup { id: u32, pipeline: u32, group: u32, entries: Vec<Entry> },
    /// A render pass (`MTLRenderCommandEncoder`) on a color target, its draws in order.
    RenderPass {
        target: u32,
        #[serde(default)]
        clear: Option<[f64; 4]>,
        draws: Vec<Draw>,
    },
    /// A blit (`MTLBlitCommandEncoder copyFromTexture:`): a whole-texture copy between textures of one size and format.
    CopyTexture { src: u32, dst: u32 },
    /// Show a texture: the host's presentation (a canvas, the display's scanout; here a PPM file).
    Present { texture: u32, #[serde(default)] name: Option<String> },
}

#[derive(Debug, Deserialize)]
pub struct Stage {
    pub module: u32,
    pub entry: String,
}

#[derive(Debug, Deserialize)]
#[serde(untagged)]
pub enum Entry {
    Buffer { binding: u32, buffer: u32, #[serde(default)] offset: u64, #[serde(default)] size: Option<u64> },
    Texture { binding: u32, texture: u32 },
    Sampler { binding: u32, sampler: u32 },
}

#[derive(Debug, Deserialize)]
pub struct Draw {
    pub pipeline: u32,
    /// group number (a JSON key, so a string) -> bind group id
    pub bind_groups: HashMap<String, u32>,
    pub vertex_count: u32,
    #[serde(default = "one")]
    pub instance_count: u32,
}

fn one() -> u32 {
    1
}

#[derive(Debug, Deserialize, Default, Clone, Copy)]
#[serde(rename_all = "snake_case")]
pub enum Filter {
    #[default]
    Nearest,
    Linear,
}

#[derive(Debug, Deserialize, Default, Clone, Copy)]
#[serde(rename_all = "kebab-case")]
pub enum Address {
    #[default]
    ClampToEdge,
    Repeat,
    MirrorRepeat,
}

#[derive(Debug, Deserialize, Default, Clone, Copy)]
#[serde(rename_all = "kebab-case")]
pub enum Topology {
    TriangleList,
    #[default]
    TriangleStrip,
    LineList,
    PointList,
}

/// A presented frame: tightly packed RGBA8 rows.
pub struct Frame {
    pub name: String,
    pub width: u32,
    pub height: u32,
    pub rgba: Vec<u8>,
}

pub fn hex_decode(s: &str) -> Result<Vec<u8>, String> {
    if s.len() % 2 != 0 {
        return Err("odd hex length".into());
    }
    (0..s.len())
        .step_by(2)
        .map(|i| u8::from_str_radix(&s[i..i + 2], 16).map_err(|e| e.to_string()))
        .collect()
}

fn format(name: &str) -> Result<wgpu::TextureFormat, String> {
    Ok(match name {
        "rgba8unorm" => wgpu::TextureFormat::Rgba8Unorm,
        "bgra8unorm" => wgpu::TextureFormat::Bgra8Unorm,
        "rgba8unorm-srgb" => wgpu::TextureFormat::Rgba8UnormSrgb,
        "bgra8unorm-srgb" => wgpu::TextureFormat::Bgra8UnormSrgb,
        "rgba16float" => wgpu::TextureFormat::Rgba16Float,
        other => return Err(format!("texture format {other} is not handled yet")),
    })
}

/// Rewrites `@group(N)` attributes by `remap` (a stage translated on its own uses groups another stage also uses).
pub fn remap_groups(wgsl: &str, remap: &HashMap<String, u32>) -> String {
    let remap: HashMap<u32, u32> = remap.iter().filter_map(|(k, v)| Some((k.parse().ok()?, *v))).collect();
    if remap.is_empty() {
        return wgsl.to_string();
    }
    let mut out = String::with_capacity(wgsl.len());
    let mut rest = wgsl;
    while let Some(i) = rest.find("@group(") {
        out.push_str(&rest[..i + 7]);
        rest = &rest[i + 7..];
        let end = rest.find(')').unwrap_or(0);
        let n: u32 = rest[..end].trim().parse().unwrap_or(u32::MAX);
        out.push_str(&remap.get(&n).copied().unwrap_or(n).to_string());
        rest = &rest[end..];
    }
    out.push_str(rest);
    out
}

struct Tex {
    texture: wgpu::Texture,
    view: wgpu::TextureView,
    format: wgpu::TextureFormat,
    width: u32,
    height: u32,
}

/// The replay engine: one wgpu device and the guest's objects by id.
pub struct Replayer {
    pub device: wgpu::Device,
    pub queue: wgpu::Queue,
    buffers: HashMap<u32, wgpu::Buffer>,
    textures: HashMap<u32, Tex>,
    samplers: HashMap<u32, wgpu::Sampler>,
    shaders: HashMap<u32, wgpu::ShaderModule>,
    pipelines: HashMap<u32, wgpu::RenderPipeline>,
    bind_groups: HashMap<u32, wgpu::BindGroup>,
    pub frames: Vec<Frame>,
    /// Commands replayed and GPU submissions made, for profiling.
    pub commands: u64,
    pub submits: u64,
}

impl Replayer {
    /// A device on the default adapter of `backends`.
    pub async fn new(backends: wgpu::Backends) -> Result<Self, String> {
        let mut desc = wgpu::InstanceDescriptor::new_without_display_handle();
        desc.backends = backends;
        let instance = wgpu::Instance::new(desc);
        let adapter = instance
            .request_adapter(&wgpu::RequestAdapterOptions::default())
            .await
            .map_err(|e| format!("no adapter: {e}"))?;
        let (device, queue) = adapter
            .request_device(&wgpu::DeviceDescriptor {
                label: Some("metal2webgpu"),
                required_features: wgpu::Features::empty(),
                required_limits: wgpu::Limits::default(),
                experimental_features: wgpu::ExperimentalFeatures::disabled(),
                memory_hints: wgpu::MemoryHints::Performance,
                trace: wgpu::Trace::Off,
            })
            .await
            .map_err(|e| format!("request_device: {e}"))?;
        Ok(Replayer {
            device,
            queue,
            buffers: HashMap::new(),
            textures: HashMap::new(),
            samplers: HashMap::new(),
            shaders: HashMap::new(),
            pipelines: HashMap::new(),
            bind_groups: HashMap::new(),
            frames: Vec::new(),
            commands: 0,
            submits: 0,
        })
    }

    /// Replays one command. Validation errors of wgpu are returned as errors (an error scope per command).
    pub async fn run(&mut self, cmd: Cmd) -> Result<(), String> {
        self.commands += 1;
        let guard = self.device.push_error_scope(wgpu::ErrorFilter::Validation);
        let r = self.apply(cmd).await;
        let scope = guard.pop().await;
        r?;
        if let Some(e) = scope {
            return Err(format!("wgpu validation: {e}"));
        }
        Ok(())
    }

    fn tex(&self, id: u32) -> Result<&Tex, String> {
        self.textures.get(&id).ok_or_else(|| format!("no texture {id}"))
    }

    async fn apply(&mut self, cmd: Cmd) -> Result<(), String> {
        let d = &self.device;
        match cmd {
            Cmd::Buffer { id, size, data } => {
                let size = size.max(16).next_multiple_of(4);
                let b = d.create_buffer(&wgpu::BufferDescriptor {
                    label: None,
                    size,
                    usage: wgpu::BufferUsages::VERTEX
                        | wgpu::BufferUsages::INDEX
                        | wgpu::BufferUsages::UNIFORM
                        | wgpu::BufferUsages::STORAGE
                        | wgpu::BufferUsages::COPY_DST
                        | wgpu::BufferUsages::COPY_SRC,
                    mapped_at_creation: false,
                });
                if let Some(h) = data {
                    let mut bytes = hex_decode(&h)?;
                    bytes.resize(bytes.len().next_multiple_of(4), 0);
                    self.queue.write_buffer(&b, 0, &bytes);
                }
                self.buffers.insert(id, b);
            }
            Cmd::WriteBuffer { id, offset, data } => {
                let b = self.buffers.get(&id).ok_or_else(|| format!("no buffer {id}"))?;
                let mut bytes = hex_decode(&data)?;
                bytes.resize(bytes.len().next_multiple_of(4), 0);
                self.queue.write_buffer(b, offset, &bytes);
            }
            Cmd::Texture { id, width, height, format: f, data } => {
                let format = format(&f)?;
                let size = wgpu::Extent3d { width, height, depth_or_array_layers: 1 };
                let texture = d.create_texture(&wgpu::TextureDescriptor {
                    label: None,
                    size,
                    mip_level_count: 1,
                    sample_count: 1,
                    dimension: wgpu::TextureDimension::D2,
                    format,
                    usage: wgpu::TextureUsages::TEXTURE_BINDING
                        | wgpu::TextureUsages::RENDER_ATTACHMENT
                        | wgpu::TextureUsages::COPY_SRC
                        | wgpu::TextureUsages::COPY_DST,
                    view_formats: &[],
                });
                if let Some(h) = data {
                    let bytes = hex_decode(&h)?;
                    self.queue.write_texture(
                        wgpu::TexelCopyTextureInfo {
                            texture: &texture,
                            mip_level: 0,
                            origin: wgpu::Origin3d::ZERO,
                            aspect: wgpu::TextureAspect::All,
                        },
                        &bytes,
                        wgpu::TexelCopyBufferLayout {
                            offset: 0,
                            bytes_per_row: Some(width * 4),
                            rows_per_image: Some(height),
                        },
                        size,
                    );
                }
                let view = texture.create_view(&wgpu::TextureViewDescriptor::default());
                self.textures.insert(id, Tex { texture, view, format, width, height });
            }
            Cmd::Sampler { id, mag, min, address } => {
                let f = |x: Filter| match x {
                    Filter::Nearest => wgpu::FilterMode::Nearest,
                    Filter::Linear => wgpu::FilterMode::Linear,
                };
                let a = match address {
                    Address::ClampToEdge => wgpu::AddressMode::ClampToEdge,
                    Address::Repeat => wgpu::AddressMode::Repeat,
                    Address::MirrorRepeat => wgpu::AddressMode::MirrorRepeat,
                };
                let s = d.create_sampler(&wgpu::SamplerDescriptor {
                    label: None,
                    address_mode_u: a,
                    address_mode_v: a,
                    address_mode_w: a,
                    mag_filter: f(mag),
                    min_filter: f(min),
                    ..Default::default()
                });
                self.samplers.insert(id, s);
            }
            Cmd::Shader { id, wgsl, group_remap } => {
                let src = remap_groups(&wgsl, &group_remap);
                let m = d.create_shader_module(wgpu::ShaderModuleDescriptor {
                    label: None,
                    source: wgpu::ShaderSource::Wgsl(src.into()),
                });
                self.shaders.insert(id, m);
            }
            Cmd::RenderPipeline { id, vs, fs, format: f, topology, blend } => {
                let format = format(&f)?;
                let vm = self.shaders.get(&vs.module).ok_or("no vertex module")?;
                let fm = self.shaders.get(&fs.module).ok_or("no fragment module")?;
                let targets = [Some(wgpu::ColorTargetState {
                    format,
                    blend: blend.then_some(wgpu::BlendState::PREMULTIPLIED_ALPHA_BLENDING),
                    write_mask: wgpu::ColorWrites::ALL,
                })];
                let p = d.create_render_pipeline(&wgpu::RenderPipelineDescriptor {
                    label: None,
                    layout: None,
                    vertex: wgpu::VertexState {
                        module: vm,
                        entry_point: Some(&vs.entry),
                        compilation_options: Default::default(),
                        buffers: &[],
                    },
                    primitive: wgpu::PrimitiveState {
                        topology: match topology {
                            Topology::TriangleList => wgpu::PrimitiveTopology::TriangleList,
                            Topology::TriangleStrip => wgpu::PrimitiveTopology::TriangleStrip,
                            Topology::LineList => wgpu::PrimitiveTopology::LineList,
                            Topology::PointList => wgpu::PrimitiveTopology::PointList,
                        },
                        ..Default::default()
                    },
                    depth_stencil: None,
                    multisample: wgpu::MultisampleState::default(),
                    fragment: Some(wgpu::FragmentState {
                        module: fm,
                        entry_point: Some(&fs.entry),
                        compilation_options: Default::default(),
                        targets: &targets,
                    }),
                    multiview_mask: None,
                    cache: None,
                });
                self.pipelines.insert(id, p);
            }
            Cmd::BindGroup { id, pipeline, group, entries } => {
                let p = self.pipelines.get(&pipeline).ok_or_else(|| format!("no pipeline {pipeline}"))?;
                let layout = p.get_bind_group_layout(group);
                let mut es = Vec::new();
                for e in &entries {
                    es.push(match e {
                        Entry::Buffer { binding, buffer, offset, size } => wgpu::BindGroupEntry {
                            binding: *binding,
                            resource: wgpu::BindingResource::Buffer(wgpu::BufferBinding {
                                buffer: self.buffers.get(buffer).ok_or_else(|| format!("no buffer {buffer}"))?,
                                offset: *offset,
                                size: size.and_then(wgpu::BufferSize::new),
                            }),
                        },
                        Entry::Texture { binding, texture } => wgpu::BindGroupEntry {
                            binding: *binding,
                            resource: wgpu::BindingResource::TextureView(&self.tex(*texture)?.view),
                        },
                        Entry::Sampler { binding, sampler } => wgpu::BindGroupEntry {
                            binding: *binding,
                            resource: wgpu::BindingResource::Sampler(
                                self.samplers.get(sampler).ok_or_else(|| format!("no sampler {sampler}"))?,
                            ),
                        },
                    });
                }
                let bg = d.create_bind_group(&wgpu::BindGroupDescriptor { label: None, layout: &layout, entries: &es });
                self.bind_groups.insert(id, bg);
            }
            Cmd::RenderPass { target, clear, draws } => {
                let t = self.tex(target)?;
                let mut enc = d.create_command_encoder(&wgpu::CommandEncoderDescriptor::default());
                {
                    let mut pass = enc.begin_render_pass(&wgpu::RenderPassDescriptor {
                        label: None,
                        color_attachments: &[Some(wgpu::RenderPassColorAttachment {
                            view: &t.view,
                            depth_slice: None,
                            resolve_target: None,
                            ops: wgpu::Operations {
                                load: match clear {
                                    Some([r, g, b, a]) => wgpu::LoadOp::Clear(wgpu::Color { r, g, b, a }),
                                    None => wgpu::LoadOp::Load,
                                },
                                store: wgpu::StoreOp::Store,
                            },
                        })],
                        depth_stencil_attachment: None,
                        timestamp_writes: None,
                        occlusion_query_set: None,
                        multiview_mask: None,
                    });
                    for dr in &draws {
                        let p = self.pipelines.get(&dr.pipeline).ok_or_else(|| format!("no pipeline {}", dr.pipeline))?;
                        pass.set_pipeline(p);
                        for (g, bg) in &dr.bind_groups {
                            let g: u32 = g.parse().map_err(|_| format!("bind group number {g}"))?;
                            let bg = self.bind_groups.get(bg).ok_or_else(|| format!("no bind group {bg}"))?;
                            pass.set_bind_group(g, bg, &[]);
                        }
                        pass.draw(0..dr.vertex_count, 0..dr.instance_count);
                    }
                }
                self.queue.submit([enc.finish()]);
                self.submits += 1;
            }
            Cmd::CopyTexture { src, dst } => {
                let (s, t) = (self.tex(src)?, self.tex(dst)?);
                if (s.width, s.height, s.format) != (t.width, t.height, t.format) {
                    return Err("copy_texture: textures differ in size or format".into());
                }
                let mut enc = d.create_command_encoder(&wgpu::CommandEncoderDescriptor::default());
                enc.copy_texture_to_texture(
                    s.texture.as_image_copy(),
                    t.texture.as_image_copy(),
                    wgpu::Extent3d { width: s.width, height: s.height, depth_or_array_layers: 1 },
                );
                self.queue.submit([enc.finish()]);
                self.submits += 1;
            }
            Cmd::Present { texture, name } => {
                let frame = self.read_texture(texture).await?;
                let name = name.unwrap_or_else(|| format!("frame{}", self.frames.len()));
                self.frames.push(Frame { name, ..frame });
            }
        }
        Ok(())
    }

    /// Reads a texture back as RGBA8 (BGRA formats swizzled).
    pub async fn read_texture(&mut self, id: u32) -> Result<Frame, String> {
        let t = self.tex(id)?;
        let (w, h) = (t.width, t.height);
        let row = (w * 4).next_multiple_of(wgpu::COPY_BYTES_PER_ROW_ALIGNMENT);
        let staging = self.device.create_buffer(&wgpu::BufferDescriptor {
            label: None,
            size: (row * h) as u64,
            usage: wgpu::BufferUsages::MAP_READ | wgpu::BufferUsages::COPY_DST,
            mapped_at_creation: false,
        });
        let mut enc = self.device.create_command_encoder(&wgpu::CommandEncoderDescriptor::default());
        enc.copy_texture_to_buffer(
            t.texture.as_image_copy(),
            wgpu::TexelCopyBufferInfo {
                buffer: &staging,
                layout: wgpu::TexelCopyBufferLayout { offset: 0, bytes_per_row: Some(row), rows_per_image: Some(h) },
            },
            wgpu::Extent3d { width: w, height: h, depth_or_array_layers: 1 },
        );
        let bgra = matches!(t.format, wgpu::TextureFormat::Bgra8Unorm | wgpu::TextureFormat::Bgra8UnormSrgb);
        self.queue.submit([enc.finish()]);
        self.submits += 1;
        let slice = staging.slice(..);
        slice.map_async(wgpu::MapMode::Read, |_| {});
        self.device.poll(wgpu::PollType::wait_indefinitely()).map_err(|e| e.to_string())?;
        let data = slice.get_mapped_range();
        let mut rgba = Vec::with_capacity((w * h * 4) as usize);
        for y in 0..h {
            let r = &data[(y * row) as usize..(y * row + w * 4) as usize];
            for px in r.chunks_exact(4) {
                if bgra {
                    rgba.extend_from_slice(&[px[2], px[1], px[0], px[3]]);
                } else {
                    rgba.extend_from_slice(px);
                }
            }
        }
        drop(data);
        staging.unmap();
        Ok(Frame { name: String::new(), width: w, height: h, rgba })
    }
}
