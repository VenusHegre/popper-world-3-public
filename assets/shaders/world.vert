#version 450

layout(location = 0) in vec3 in_pos;
layout(location = 1) in vec3 in_normal;
layout(location = 2) in vec4 in_color;
layout(location = 3) in vec2 in_geo_meta;

layout(set = 1, binding = 0) uniform WorldFrameUniforms {
    mat4 view_proj;
    vec4 camera_params;
    vec4 sun_dir_and_layer;
    vec4 model_offset;
    vec4 deform_params;
} u_frame;

layout(location = 0) out vec3 out_normal;
layout(location = 1) out vec4 out_color;
layout(location = 2) out vec2 out_geo_meta;
layout(location = 3) out vec3 out_rel_pos;
layout(location = 4) out vec3 out_local_pos;

void main() {
    vec3 local_p = in_pos;
    float amp = u_frame.deform_params.x;
    float freq = max(0.01, u_frame.deform_params.y);
    int dmode = int(floor(u_frame.deform_params.z + 0.5));
    float t = u_frame.camera_params.w * freq + u_frame.deform_params.w;
    if (dmode == 1 && abs(amp) > 1e-5) {
        local_p.y += sin(local_p.x * 4.0 + local_p.z * 4.0 + t * 6.2831853) * amp;
    } else if (dmode == 2 && abs(amp) > 1e-5) {
        float pulse = 1.0 + sin(t * 6.2831853) * amp;
        local_p *= pulse;
    } else if (dmode == 3 && abs(amp) > 1e-5) {
        float sq = sin(t * 6.2831853) * amp;
        local_p.y *= max(0.2, 1.0 + sq);
        float inv_xz = 1.0 / sqrt(max(0.2, 1.0 + sq));
        local_p.x *= inv_xz;
        local_p.z *= inv_xz;
    }
    vec3 rel_pos = local_p + u_frame.model_offset.xyz;
    vec4 clip_pos = u_frame.view_proj * vec4(rel_pos, 1.0);
    float fcoef = u_frame.camera_params.x;
    if (fcoef > 0.0 && clip_pos.w > 0.0) {
        clip_pos.z = log2(max(1e-6, clip_pos.w + 1.0)) * fcoef * clip_pos.w;
    }
    gl_Position = clip_pos;
    out_normal = normalize(in_normal);
    out_color = in_color;
    out_geo_meta = in_geo_meta;
    out_rel_pos = rel_pos;
    out_local_pos = local_p;
}