#version 450
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require

layout(set = 0, binding = 0) uniform texture2D u_textures[];
layout(set = 0, binding = 1) uniform sampler u_samplers[];

layout(buffer_reference, std430) readonly buffer FrameBuffer {
    mat4 vp;
    mat4 light_vp;
    vec4 sun_dir_ambient;
    uint shadow_tex_idx;
    uint shadow_samp_idx;
    uint color_samp_idx;
    uint flags;
};

layout(push_constant) uniform ScenePush {
    uint64_t frame_bda;
    uint64_t instances_bda;
} pc;

layout(location = 0) in vec3 v_world_normal;
layout(location = 1) in vec2 v_uv;
layout(location = 2) in vec4 v_color;
layout(location = 3) in vec4 v_light_pos;
layout(location = 4) flat in uint v_tex_idx;

layout(location = 0) out vec4 out_color;

float sample_shadow_pcf3x3(FrameBuffer frame, vec3 light_pos, float ndl) {
    if (frame.shadow_tex_idx == 0xFFFFFFFFu) {
        return 1.0;
    }
    vec2 uv = light_pos.xy * 0.5 + 0.5;
    float cur_z = light_pos.z;
    if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0 || cur_z < 0.0 || cur_z > 1.0) {
        return 1.0;
    }
    float bias = max(0.0045 * (1.0 - ndl), 0.0012);
    float texel = 1.0 / 2048.0;
    float lit = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            float map_z = texture(
                sampler2D(u_textures[nonuniformEXT(frame.shadow_tex_idx)], u_samplers[nonuniformEXT(frame.shadow_samp_idx)]),
                uv + vec2(float(x), float(y)) * texel
            ).r;
            lit += (cur_z - bias <= map_z) ? 1.0 : 0.0;
        }
    }
    return lit * (1.0 / 9.0);
}

void main() {
    FrameBuffer frame = FrameBuffer(pc.frame_bda);
    vec3 base = v_color.rgb;
    float alpha = v_color.a;
    if (v_tex_idx != 0xFFFFFFFFu) {
        vec4 tex = texture(
            sampler2D(u_textures[nonuniformEXT(v_tex_idx)], u_samplers[nonuniformEXT(frame.color_samp_idx)]),
            v_uv
        );
        base *= tex.rgb;
        alpha *= tex.a;
    }
    vec3 n = normalize(v_world_normal);
    vec3 l = normalize(frame.sun_dir_ambient.xyz);
    float ndl = max(dot(n, l), 0.0);
    float shadow = (ndl > 0.0) ? sample_shadow_pcf3x3(frame, v_light_pos.xyz / v_light_pos.w, ndl) : 1.0;
    float hemi = 0.5 + 0.5 * n.y;
    float ambient = frame.sun_dir_ambient.w * (0.55 + 0.45 * hemi);
    float lit = ambient + (1.0 - frame.sun_dir_ambient.w) * ndl * shadow;
    out_color = vec4(base * lit, alpha);
}
