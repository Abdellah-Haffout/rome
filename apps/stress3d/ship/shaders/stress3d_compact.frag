#version 450
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require

layout(push_constant) uniform StressPush {
    mat4 vp;
    vec4 sun_dir_ambient;
    uint64_t bodies_bda;
    uint _p0;
    uint _p1;
} pc;

layout(location = 0) in vec3 v_world_normal;
layout(location = 1) in vec4 v_color;

layout(location = 0) out vec4 out_color;

void main() {
    vec3 n = normalize(v_world_normal);
    vec3 l = normalize(pc.sun_dir_ambient.xyz);
    float ndl = max(dot(n, l), 0.0);
    float hemi = 0.5 + 0.5 * n.y;
    float ambient = pc.sun_dir_ambient.w * (0.55 + 0.45 * hemi);
    float lit = ambient + (1.0 - pc.sun_dir_ambient.w) * ndl;
    out_color = vec4(v_color.rgb * lit, v_color.a);
}
