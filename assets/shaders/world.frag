#version 450

layout(location = 0) in vec3 in_normal;
layout(location = 1) in vec4 in_color;
layout(location = 2) in vec2 in_geo_meta;
layout(location = 3) in vec3 in_rel_pos;
layout(location = 4) in vec3 in_local_pos;

layout(set = 3, binding = 0) uniform FragFrameUniforms {
    mat4 view_proj;
    vec4 camera_params;
    vec4 sun_dir_and_layer;
} u_frag;

layout(location = 0) out vec4 out_frag_color;

float hash31(vec3 p) {
    p = fract(p * 0.1031);
    p += dot(p, p.yzx + 33.33);
    return fract((p.x + p.y) * p.z);
}

void main() {
    vec3 n = normalize(gl_FrontFacing ? in_normal : -in_normal);
    vec3 sun_dir = normalize(u_frag.sun_dir_and_layer.xyz);
    vec3 view_dir = normalize(-in_rel_pos);
    vec3 half_vec = normalize(sun_dir + view_dir);
    float ndotl = dot(n, sun_dir);
    float day_factor = smoothstep(-0.18, 0.25, ndotl);
    vec3 base_rgb = in_color.rgb;

    if (in_geo_meta.y > 0.5 && in_geo_meta.y < 1.5) {
        float lighting = mix(0.22, 0.35 + 0.75 * max(ndotl, 0.0), day_factor);
        if (in_geo_meta.x < 0.0) {
            float spec = pow(max(dot(n, half_vec), 0.0), 32.0) * 0.28 * day_factor;
            base_rgb += vec3(spec * 0.85, spec * 0.92, spec);
        }
        out_frag_color = vec4(base_rgb * lighting, in_color.a);
        return;
    }

    int packed_x = int(floor(in_geo_meta.x + 0.5));
    float spec_intensity = (float(packed_x / 256) / 255.0) * 2.0;
    float spec_sharpness = clamp(float(packed_x - (packed_x / 256) * 256) / 255.0, 0.0, 1.0);

    float ay = abs(in_geo_meta.y);
    int pat = int(floor(ay * 0.01 + 0.001));
    float rem1 = ay - float(pat) * 100.0;
    int rim_byte = int(floor(rem1 * 0.1 + 0.001));
    float rim_intensity = (float(rim_byte) / 255.0) * 2.0;
    float emissive = max(0.0, rem1 - float(rim_byte) * 10.0);

    if (pat == 1) {
        float g = hash31(floor(in_local_pos * 18.0));
        base_rgb *= mix(0.82, 1.18, g);
    } else if (pat == 2) {
        float ring = sin(length(in_local_pos.xz) * 26.0 + in_local_pos.y * 4.0);
        base_rgb *= mix(0.84, 1.12, ring * 0.5 + 0.5);
    } else if (pat == 3) {
        vec3 grid = abs(fract(in_local_pos * 4.0 - 0.5) - 0.5);
        float line = smoothstep(0.06, 0.01, min(min(grid.x, grid.y), grid.z));
        base_rgb = mix(base_rgb * 0.75, base_rgb * 1.45 + vec3(0.15), line);
    }

    // 經驗派著色：半球環境光 + Blinn-Phong 高光 + 邊緣光 (Rim Light) + 自發光
    float hemi_t = n.y * 0.5 + 0.5;
    vec3 hemi_ambient = mix(vec3(0.14, 0.15, 0.18), vec3(0.32, 0.36, 0.42), hemi_t);
    vec3 diffuse = base_rgb * (hemi_ambient + vec3(0.75) * max(ndotl, 0.0) * day_factor);
    float shininess = mix(6.0, 160.0, spec_sharpness * spec_sharpness);
    float spec_term = pow(max(dot(n, half_vec), 0.0), shininess) * spec_intensity * day_factor;
    float rim_fresnel = pow(1.0 - max(dot(n, view_dir), 0.0), 3.0) * rim_intensity;
    vec3 final_rgb = diffuse + vec3(spec_term) + mix(base_rgb, vec3(1.0), 0.35) * rim_fresnel + base_rgb * emissive;
    out_frag_color = vec4(final_rgb, in_color.a);
}