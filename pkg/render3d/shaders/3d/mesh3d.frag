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
layout(location = 4) in vec3 v_rel_pos;
layout(location = 5) flat in uint v_tex_idx;
layout(location = 6) flat in uint v_pbr_tex;
layout(location = 7) flat in uint v_pbr_params;

layout(location = 0) out vec4 out_color;

const float PI = 3.14159265359;
const float SUN_RADIANCE = 3.2;

vec3 srgb_to_linear(vec3 c) {
    return pow(max(c, vec3(0.0)), vec3(2.2));
}

vec3 aces_tonemap(vec3 x) {
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

vec3 perturb_normal(vec3 n, vec3 p, vec2 uv, vec3 map_n, float scale) {
    // Vulkan framebuffer Y points down, so negate dFdy to restore right-handed screen-up derivatives.
    vec3 dp1 = dFdx(p);
    vec3 dp2 = -dFdy(p);
    vec2 duv1 = dFdx(uv);
    vec2 duv2 = -dFdy(uv);
    vec3 dp2perp = cross(dp2, n);
    vec3 dp1perp = cross(n, dp1);
    vec3 T = dp2perp * duv1.x + dp1perp * duv2.x;
    // glTF/OpenGL normal maps have +G pointing toward image top (-v).
    vec3 B = -(dp2perp * duv1.y + dp1perp * duv2.y);
    float max_tb = max(dot(T, T), dot(B, B));
    if (max_tb < 1e-10) {
        return n;
    }
    float invmax = inversesqrt(max_tb);
    mat3 tbn = mat3(T * invmax, B * invmax, n);
    vec3 mn = map_n * 2.0 - 1.0;
    mn.xy *= scale;
    return normalize(tbn * mn);
}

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

    // Base color in linear space (vertex sRGB tint * hardware-decoded SRGB albedo texture).
    vec3 albedo = srgb_to_linear(v_color.rgb);
    float alpha = v_color.a;
    if (v_tex_idx != 0xFFFFFFFFu) {
        vec4 tex = texture(
            sampler2D(u_textures[nonuniformEXT(v_tex_idx)], u_samplers[nonuniformEXT(frame.color_samp_idx)]),
            v_uv
        );
        albedo *= tex.rgb;
        alpha *= tex.a;
    }

    // Unpack PBR parameters (word 19); zero-initialized buffers fall back cleanly to rough dielectric.
    float metallic = 0.0;
    float roughness = 0.85;
    float normal_scale = 1.0;
    if ((v_pbr_params & 0x01000000u) != 0u) {
        metallic = float(v_pbr_params & 0xFFu) * (1.0 / 255.0);
        roughness = float((v_pbr_params >> 8u) & 0xFFu) * (1.0 / 255.0);
        normal_scale = float((v_pbr_params >> 16u) & 0xFFu) * (2.0 / 255.0);
    }

    // Optional glTF metallicRoughnessTexture (G = roughness, B = metallic) & normalTexture.
    uint mr_tex = v_pbr_tex & 0xFFFFu;
    uint norm_tex = (v_pbr_tex >> 16u) & 0xFFFFu;
    if (mr_tex != 0xFFFFu) {
        vec4 mr = texture(
            sampler2D(u_textures[nonuniformEXT(mr_tex)], u_samplers[nonuniformEXT(frame.color_samp_idx)]),
            v_uv
        );
        roughness *= mr.g;
        metallic *= mr.b;
    }
    roughness = clamp(roughness, 0.045, 1.0);
    metallic = clamp(metallic, 0.0, 1.0);

    vec3 N = normalize(v_world_normal);
    if (norm_tex != 0xFFFFu) {
        vec3 map_n = texture(
            sampler2D(u_textures[nonuniformEXT(norm_tex)], u_samplers[nonuniformEXT(frame.color_samp_idx)]),
            v_uv
        ).rgb;
        N = perturb_normal(N, v_rel_pos, v_uv, map_n, normal_scale);
    }

    // Camera-relative Floating Origin -> camera is strictly at (0, 0, 0).
    vec3 V = normalize(-v_rel_pos);
    vec3 L = normalize(frame.sun_dir_ambient.xyz);
    vec3 H = normalize(V + L);

    float NdotL = max(dot(N, L), 0.0);
    float NdotV = max(dot(N, V), 1e-4);
    float NdotH = max(dot(N, H), 0.0);
    float VdotH = max(dot(V, H), 0.0);

    // Cook-Torrance GGX direct sun lighting + 3x3 PCF shadow map.
    float a = roughness * roughness;
    float a2 = a * a;
    float d_denom = NdotH * NdotH * (a2 - 1.0) + 1.0;
    float D = a2 / (PI * d_denom * d_denom + 1e-7);

    float k = ((roughness + 1.0) * (roughness + 1.0)) * 0.125;
    float Gv = NdotV / (NdotV * (1.0 - k) + k);
    float Gl = NdotL / (NdotL * (1.0 - k) + k);
    float G = Gv * Gl;

    vec3 F0 = mix(vec3(0.04), albedo, metallic);
    vec3 F = F0 + (1.0 - F0) * pow(1.0 - VdotH, 5.0);

    vec3 spec = (D * G * F) / (4.0 * NdotV * NdotL + 1e-5);
    vec3 kD = (1.0 - F) * (1.0 - metallic);
    float shadow = (NdotL > 0.0) ? sample_shadow_pcf3x3(frame, v_light_pos.xyz / v_light_pos.w, NdotL) : 1.0;
    vec3 direct = (kD * albedo * (1.0 / PI) + spec) * SUN_RADIANCE * NdotL * shadow;

    // Hemisphere sky/ground ambient diffuse + Fresnel-aware ambient specular (keeps metals vivid).
    float hemi = 0.5 + 0.5 * N.y;
    vec3 sky_ground = mix(vec3(0.45, 0.47, 0.52), vec3(0.95, 1.0, 1.06), hemi);
    vec3 ambient_diff = (1.0 - metallic) * albedo * sky_ground * frame.sun_dir_ambient.w;

    vec3 R = reflect(-V, N);
    float r_hemi = 0.5 + 0.5 * R.y;
    vec3 env_spec = mix(vec3(0.24, 0.26, 0.30), vec3(0.92, 0.98, 1.08), r_hemi);
    vec3 F_amb = F0 + (max(vec3(1.0 - roughness), F0) - F0) * pow(1.0 - NdotV, 5.0);
    vec3 ambient_spec = F_amb * env_spec * frame.sun_dir_ambient.w * (1.15 - 0.55 * roughness);

    vec3 hdr = direct + ambient_diff + ambient_spec;
    out_color = vec4(aces_tonemap(hdr), alpha);
}
