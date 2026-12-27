#version 450

layout(location = 0) in vec2 in_uv;
layout(location = 1) in vec4 in_tint;

layout(set = 2, binding = 0) uniform sampler2D u_screen_tex;

layout(location = 0) out vec4 out_frag_color;

void main() {
    vec4 tex_col = texture(u_screen_tex, in_uv);
    out_frag_color = vec4(tex_col.rgb * in_tint.rgb, tex_col.a * in_tint.a);
}