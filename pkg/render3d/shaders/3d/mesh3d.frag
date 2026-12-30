#version 450
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require

layout(set = 0, binding = 0) uniform texture2D u_textures[];
layout(set = 0, binding = 1) uniform sampler u_samplers[];

layout(push_constant) uniform ScenePush {
    mat4 vp;
    vec4 sun_dir_ambient;
    uint64_t instances_bda;
    uint samp_idx;
    uint base_instance_offset;
} pc;

layout(location = 0) in vec3 v_world_normal;
layout(location = 1) in vec2 v_uv;
layout(location = 2) in vec4 v_color;
layout(location = 3) flat in uint v_tex_idx;
layout(location = 4) flat in uint v_samp_idx;

layout(location = 0) out vec4 out_color;

void main() {
    vec3 base = v_color.rgb;
    float alpha = v_color.a;
    if (v_tex_idx != 0xFFFFFFFFu) {
        vec4 tex = texture(
            sampler2D(u_textures[nonuniformEXT(v_tex_idx)], u_samplers[nonuniformEXT(v_samp_idx)]),
            v_uv
        );
        base *= tex.rgb;
        alpha *= tex.a;
    }
    vec3 n = normalize(v_world_normal);
    vec3 l = normalize(pc.sun_dir_ambient.xyz);
    float ndl = max(dot(n, l), 0.0);
    // Gentle hemisphere ambient so shaded sides still show clear 3D form.
    float hemi = 0.5 + 0.5 * n.y;
    float ambient = pc.sun_dir_ambient.w * (0.55 + 0.45 * hemi);
    float lit = ambient + (1.0 - pc.sun_dir_ambient.w) * ndl;
    out_color = vec4(base * lit, alpha);
}
