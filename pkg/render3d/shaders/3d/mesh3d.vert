#version 450
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require

// Per-vertex attributes (binding = 0, 32 B stride).
layout(location = 0) in vec3 in_pos;
layout(location = 1) in vec3 in_normal;
layout(location = 2) in vec2 in_uv;

// std430-safe 80 B instance record (5 x 16 B, zero vec3).
struct Instance3D {
    mat4 model;       // camera-relative Floating-Origin transform (64 B)
    uint rgba;        // packed RGBA8 albedo tint (4 B)
    uint tex_idx;     // Bindless Set 0 texture index, or 0xFFFFFFFF for untextured (4 B)
    uint flags;       // reserved (4 B)
    uint _pad;        // 16 B alignment (4 B)
};

// std430-safe 160 B frame uniforms (10 x 16 B, zero vec3).
layout(buffer_reference, std430) readonly buffer FrameBuffer {
    mat4 vp;
    mat4 light_vp;
    vec4 sun_dir_ambient; // xyz = normalized direction TO sun, w = ambient factor
    uint shadow_tex_idx;  // 0xFFFFFFFF = shadows disabled
    uint shadow_samp_idx;
    uint color_samp_idx;
    uint flags;
};

layout(buffer_reference, std430) readonly buffer InstanceBuffer {
    Instance3D items[];
};

// Compact permanent 16 B push constants (scalable forever via BDA!).
layout(push_constant) uniform ScenePush {
    uint64_t frame_bda;
    uint64_t instances_bda;
} pc;

layout(location = 0) out vec3 v_world_normal;
layout(location = 1) out vec2 v_uv;
layout(location = 2) out vec4 v_color;
layout(location = 3) out vec4 v_light_pos;
layout(location = 4) flat out uint v_tex_idx;

void main() {
    FrameBuffer frame = FrameBuffer(pc.frame_bda);
    InstanceBuffer buf = InstanceBuffer(pc.instances_bda);
    Instance3D inst = buf.items[gl_InstanceIndex];
    vec4 rel_pos = inst.model * vec4(in_pos, 1.0);
    gl_Position = frame.vp * rel_pos;
    v_light_pos = frame.light_vp * rel_pos;

    mat3 m3 = mat3(inst.model);
    vec3 c0 = cross(m3[1], m3[2]);
    vec3 c1 = cross(m3[2], m3[0]);
    vec3 c2 = cross(m3[0], m3[1]);
    mat3 normal_mat = mat3(c0, c1, c2);
    vec3 n = normal_mat * in_normal;
    float nlen = length(n);
    v_world_normal = (nlen > 1e-6) ? (n / nlen) : vec3(0.0, 1.0, 0.0);

    v_uv = in_uv;
    v_color = unpackUnorm4x8(inst.rgba);
    v_tex_idx = inst.tex_idx;
}
