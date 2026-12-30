#version 450
#extension GL_EXT_nonuniform_qualifier : require

layout(set = 0, binding = 0) uniform texture2D u_textures[];
layout(set = 0, binding = 1) uniform sampler u_samplers[];

layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec4 v_color;
layout(location = 2) flat in uint v_tex_idx;
layout(location = 3) flat in uint v_samp_idx;

layout(location = 0) out vec4 out_color;

void main() {
    vec4 tex = texture(
        sampler2D(u_textures[nonuniformEXT(v_tex_idx)], u_samplers[nonuniformEXT(v_samp_idx)]),
        v_uv
    );
    vec4 color = tex * v_color;
    if (color.a <= 0.01) {
        discard;
    }
    out_color = color;
}
