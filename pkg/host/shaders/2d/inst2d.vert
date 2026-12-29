#version 450

// Per-instance attributes (binding = 0, VK_VERTEX_INPUT_RATE_INSTANCE, 16 B stride).
// Matches `@repr(C) struct Instance2D { x, y, radius, rgba }` in `rome.host`.
layout(location = 0) in vec2 in_pos;
layout(location = 1) in float in_radius;
layout(location = 2) in uint in_rgba;

layout(push_constant) uniform CameraPush {
    vec2 inv_half_extent;
    float min_world_r;
    float _pad;
} cam;

layout(location = 0) out vec2 v_local;
layout(location = 1) out vec4 v_color;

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
    float r = max(in_radius, cam.min_world_r);
    vec2 world_p = in_pos + corner * (r * 1.08);
    // Vulkan NDC: +X right, -Y up (invert Y so world +Y points upward on screen).
    vec2 ndc = vec2(world_p.x * cam.inv_half_extent.x, -world_p.y * cam.inv_half_extent.y);
    gl_Position = vec4(ndc, 0.0, 1.0);
    v_local = corner * 1.08;
    v_color = unpackUnorm4x8(in_rgba);
}
