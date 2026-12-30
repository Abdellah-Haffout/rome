#version 450
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require

layout(set = 0, binding = 0) uniform texture2D u_textures[];
layout(set = 0, binding = 1) uniform sampler u_samplers[];

layout(buffer_reference, std430) readonly buffer TintBuffer {
    vec4 tint;
};

layout(push_constant) uniform Push {
    uint64_t tint_addr;
    uint tex_idx;
    uint samp_idx;
} pc;

layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 out_color0;
layout(location = 1) out vec4 out_color1;

void main() {
    vec4 s = texture(
        sampler2D(u_textures[nonuniformEXT(pc.tex_idx)], u_samplers[nonuniformEXT(pc.samp_idx)]),
        v_uv
    );
    vec4 tint = (pc.tint_addr != 0ul) ? TintBuffer(pc.tint_addr).tint : vec4(1.0);
    vec4 c = s * tint;
    out_color0 = c;
    out_color1 = vec4(c.b, c.r, c.g, 1.0);
}
