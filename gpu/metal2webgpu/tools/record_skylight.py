#!/usr/bin/env python3
"""Record a metal2webgpu stream that draws with SkyLight's own shaders, as translated from
SkyLightShaders.air64.metallib (AirWgsl's WGSL for SimpleVertex and SimpleTextureFragment): a
textured quad, what WindowServer's compositor does for every window, then a blit, and present.

Usage: record_skylight.py VERTEX.wgsl FRAGMENT.wgsl > stream.jsonl

The data layout is the translated shaders' (each stage translated on its own):
- vertex: group 0 binding 0 = executor values (vec4<u32>: byte offset of the vertex buffer
  [Metal buffer 30, 16 bytes per vertex: float2 position, float2 texcoord], byte offset of
  Metal buffer 1 [float4x4: position = col0*x + col1*y + col3]); group 1 = Metal buffers 1, 30.
- fragment: group 1 binding 0/1 = texture 0, sampler 0; remapped to group 2 (both stages use 1).
"""
import json, struct, sys

vs, fs = open(sys.argv[1]).read(), open(sys.argv[2]).read()
def hexf(*v): return struct.pack(f'<{len(v)}f', *v).hex()
def out(**k): print(json.dumps(k))

W = H = 64
tex = bytearray()
for y in range(H):
    for x in range(W):
        c = 255 if ((x // 8) + (y // 8)) % 2 else 40
        tex += bytes([c, x * 4, y * 4, 255])
out(op='buffer', id=1, size=64, data=hexf(1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1))
out(op='buffer', id=30, size=64, data=hexf(-0.8,-0.8, 0,1,  0.8,-0.8, 1,1,  -0.8,0.8, 0,0,  0.8,0.8, 1,0))
out(op='buffer', id=2, size=16, data=struct.pack('<4I', 0, 0, 0, 0).hex())
out(op='texture', id=10, width=W, height=H, format='rgba8unorm', data=tex.hex())
out(op='sampler', id=11, mag='linear', min='linear', address='clamp-to-edge')
out(op='shader', id=20, wgsl=vs)
out(op='shader', id=21, wgsl=fs, group_remap={'1': 2})
out(op='texture', id=40, width=256, height=256, format='bgra8unorm')
out(op='texture', id=41, width=256, height=256, format='bgra8unorm')
out(op='render_pipeline', id=50, vs={'module': 20, 'entry': 'aw_main'}, fs={'module': 21, 'entry': 'aw_main'},
    format='bgra8unorm', topology='triangle-strip')
out(op='bind_group', id=60, pipeline=50, group=0, entries=[{'binding': 0, 'buffer': 2}])
out(op='bind_group', id=61, pipeline=50, group=1, entries=[{'binding': 0, 'buffer': 1}, {'binding': 1, 'buffer': 30}])
out(op='bind_group', id=62, pipeline=50, group=2, entries=[{'binding': 0, 'texture': 10}, {'binding': 1, 'sampler': 11}])
out(op='render_pass', target=40, clear=[0.1, 0.2, 0.3, 1.0],
    draws=[{'pipeline': 50, 'bind_groups': {'0': 60, '1': 61, '2': 62}, 'vertex_count': 4}])
out(op='copy_texture', src=40, dst=41)
out(op='present', texture=40, name='skylight-quad')
out(op='present', texture=41, name='skylight-quad-blit')
