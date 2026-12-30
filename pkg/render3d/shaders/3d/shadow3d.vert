#version 450
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require

layout(location = 0) in vec3 in_pos;

struct Instance3D {
    mat4 model;
    uint rgba;
    uint tex_idx;
    uint pbr_tex_packed;
    uint pbr_params;
};

layout(buffer_reference, std430) readonly buffer FrameBuffer {
    mat4 vp;
    mat4 light_vp;
    vec4 sun_dir_ambient;
    uint shadow_tex_idx;
    uint shadow_samp_idx;
    uint color_samp_idx;
    uint flags;
};

layout(buffer_reference, std430) readonly buffer InstanceBuffer {
    Instance3D items[];
};

layout(push_constant) uniform ScenePush {
    uint64_t frame_bda;
    uint64_t instances_bda;
} pc;

void main() {
    FrameBuffer frame = FrameBuffer(pc.frame_bda);
    InstanceBuffer buf = InstanceBuffer(pc.instances_bda);
    Instance3D inst = buf.items[gl_InstanceIndex];
    gl_Position = frame.light_vp * inst.model * vec4(in_pos, 1.0);
}
