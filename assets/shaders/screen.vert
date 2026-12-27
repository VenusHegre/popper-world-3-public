#version 450

layout(location = 0) in vec3 in_pos;
layout(location = 1) in vec2 in_uv;
layout(location = 2) in vec4 in_tint;

layout(set = 1, binding = 0) uniform ScreenFrameUniforms {
    mat4 view_proj;
    vec4 camera_params;
    vec4 screen_offset;
} u_frame;

layout(location = 0) out vec2 out_uv;
layout(location = 1) out vec4 out_tint;

void main() {
    vec3 rel_pos = in_pos + u_frame.screen_offset.xyz;
    vec4 clip_pos = u_frame.view_proj * vec4(rel_pos, 1.0);
    float fcoef = u_frame.camera_params.x;
    if (fcoef > 0.0 && clip_pos.w > 0.0) {
        clip_pos.z = log2(max(1e-6, clip_pos.w + 1.0)) * fcoef * clip_pos.w;
    }
    gl_Position = clip_pos;
    out_uv = in_uv;
    out_tint = in_tint;
}