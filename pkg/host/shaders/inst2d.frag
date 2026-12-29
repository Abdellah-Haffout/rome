#version 450

layout(location = 0) in vec2 v_local;
layout(location = 1) in vec4 v_color;

layout(location = 0) out vec4 out_color;

void main() {
    float d2 = dot(v_local, v_local);
    if (d2 > 1.1664) {
        discard;
    }
    float d = sqrt(d2);
    float edge = max(fwidth(d), 0.04);
    float alpha = (1.0 - smoothstep(1.0 - edge, 1.0 + edge, d)) * v_color.a;
    if (alpha <= 0.01) {
        discard;
    }
    float core = 0.82 + 0.18 * (1.0 - d * d);
    out_color = vec4(v_color.rgb * core, alpha);
}
