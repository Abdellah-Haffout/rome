#version 450

// Per-instance attributes (binding = 0, VK_VERTEX_INPUT_RATE_INSTANCE, 48 B stride = 12 u32 words).
// Exact multiple of 16 B, zero vec3, zero intermediate CPU struct copies.
layout(location = 0) in vec2 in_pos;
layout(location = 1) in vec2 in_half_size;
layout(location = 2) in vec4 in_uv_rect; // (u0, v0, u1, v1)
layout(location = 3) in uint in_tex_idx;
layout(location = 4) in uint in_samp_idx;
layout(location = 5) in uint in_rgba;
layout(location = 6) in float in_rotation;

layout(push_constant) uniform CameraPush {
    vec2 inv_half_extent;
    vec2 _pad;
} cam;

layout(location = 0) out vec2 v_uv;
layout(location = 1) out vec4 v_color;
layout(location = 2) flat out uint v_tex_idx;
layout(location = 3) flat out uint v_samp_idx;

const vec2 QUAD[6] = vec2[6](
    vec2(-1.0, -1.0),
    vec2( 1.0, -1.0),
    vec2( 1.0,  1.0),
    vec2(-1.0, -1.0),
    vec2( 1.0,  1.0),
    vec2(-1.0,  1.0)
);

void main() {
    vec2 corner = QUAD[gl_VertexIndex];
    vec2 local = corner * in_half_size;
    float c = cos(in_rotation);
    float s = sin(in_rotation);
    vec2 rotated = vec2(local.x * c - local.y * s, local.x * s + local.y * c);
    vec2 world_p = in_pos + rotated;
    // Matches `inst2d.vert`: world +Y up -> Vulkan NDC -Y up.
    vec2 ndc = vec2(world_p.x * cam.inv_half_extent.x, -world_p.y * cam.inv_half_extent.y);
    gl_Position = vec4(ndc, 0.0, 1.0);

    // PNG row-major: v=0 at top (+Y), v=1 at bottom (-Y).
    float u = (corner.x < 0.0) ? in_uv_rect.x : in_uv_rect.z;
    float v = (corner.y > 0.0) ? in_uv_rect.y : in_uv_rect.w;
    v_uv = vec2(u, v);
    v_color = unpackUnorm4x8(in_rgba);
    v_tex_idx = in_tex_idx;
    v_samp_idx = in_samp_idx;
}
