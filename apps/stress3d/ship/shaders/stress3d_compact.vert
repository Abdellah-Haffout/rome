#version 450
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require

// Per-vertex attributes from shared `MegaBuffer3D` (32 B stride).
layout(location = 0) in vec3 in_pos;
layout(location = 1) in vec3 in_normal;
layout(location = 2) in vec2 in_uv;

// std430-safe 32 B compact instance record (2 x 16 B, 2 instances per cache line!).
// Cuts CPU write & PCIe/ReBAR bandwidth by 2.5x vs general 80 B `Instance3D`!
struct CompactBody3D {
    vec4 pos_and_d; // xyz = camera-relative position, w = uniform diameter
    float spin;     // radians around +Y (computed in parallel on GPU!)
    uint rgba;      // packed RGBA8 albedo
    uint flags;     // 0 = tumbling body, 1 = arena floor slab (340 x 1 x 340), 2 = culled
    uint _pad;
};

layout(buffer_reference, std430) readonly buffer BodyBuffer {
    CompactBody3D items[];
};

// Total = 96 B (<= 128 B global push constant range).
layout(push_constant) uniform StressPush {
    mat4 vp;
    vec4 sun_dir_ambient;
    uint64_t bodies_bda;
    uint _p0;
    uint _p1;
} pc;

layout(location = 0) out vec3 v_world_normal;
layout(location = 1) out vec4 v_color;

void main() {
    BodyBuffer buf = BodyBuffer(pc.bodies_bda);
    CompactBody3D b = buf.items[gl_InstanceIndex];
    if (b.flags == 2u) {
        // Culled by CPU Frustum3D -> trivially rejected outside Reverse-Z [0, 1] before rasterization.
        gl_Position = vec4(0.0, 0.0, 2.0, 1.0);
        v_world_normal = vec3(0.0, 1.0, 0.0);
        v_color = vec4(0.0);
        return;
    }

    vec3 local_pos;
    vec3 world_n;
    if (b.flags == 1u) {
        // Floor slab: scale unit plane (340, 1, 340).
        local_pos = vec3(in_pos.x * 340.0, in_pos.y, in_pos.z * 340.0);
        world_n = in_normal;
    } else {
        float d = b.pos_and_d.w;
        float s = sin(b.spin);
        float c = cos(b.spin);
        vec3 scaled = in_pos * d;
        local_pos = vec3(
            scaled.x * c + scaled.z * s,
            scaled.y,
            -scaled.x * s + scaled.z * c
        );
        world_n = vec3(
            in_normal.x * c + in_normal.z * s,
            in_normal.y,
            -in_normal.x * s + in_normal.z * c
        );
    }

    gl_Position = pc.vp * vec4(local_pos + b.pos_and_d.xyz, 1.0);
    v_world_normal = world_n;
    v_color = unpackUnorm4x8(b.rgba);
}
