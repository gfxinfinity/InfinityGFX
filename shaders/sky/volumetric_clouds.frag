#version 300 es
precision highp float;

// InfinityGFX M5 — Half-res fly-through raymarched volumetric clouds.
// Uses timecyc top/bottom sky colors (CClouds::ms_colourTop / ms_colourBottom),
// interleaved gradient noise jitter, Henyey-Greenstein forward scattering, and
// SceneDepth occlusion so clouds never draw over foreground buildings or terrain.

in vec2 v_uv;
out vec4 fragColor;

uniform sampler2D u_scene_depth;
uniform float u_has_depth;

uniform vec3 u_sun_dir;
uniform vec3 u_sun_color;
uniform vec3 u_sky_top;
uniform vec3 u_sky_bottom;
uniform vec3 u_cam_pos;
uniform float u_time;
uniform float u_wind;
uniform int u_steps;
uniform float u_frame_index;
uniform float u_far_clip;
uniform vec2 u_resolution;

float Hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float ValueNoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);

    float a = Hash21(i);
    float b = Hash21(i + vec2(1.0, 0.0));
    float c = Hash21(i + vec2(0.0, 1.0));
    float d = Hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

float FbmClouds(vec2 p) {
    float v = 0.0;
    float a = 0.5;
    mat2 rot = mat2(0.80, 0.60, -0.60, 0.80);
    for (int i = 0; i < 4; ++i) {
        v += a * ValueNoise(p);
        p = rot * p * 2.04 + vec2(1.7, 9.2);
        a *= 0.5;
    }
    return v;
}

float InterleavedGradientNoise(vec2 frag_xy, float frame_idx) {
    vec2 p = frag_xy + fract(frame_idx * 0.61803398875) * 32.0;
    return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
}

float SampleCloudDensity(vec3 pos) {
    const float kBaseAlt = 140.0;
    const float kTopAlt = 340.0;
    float h = clamp((pos.z - kBaseAlt) / (kTopAlt - kBaseAlt), 0.0, 1.0);
    float height_shape = smoothstep(0.0, 0.18, h) * (1.0 - smoothstep(0.62, 1.0, h));
    if (height_shape <= 0.001) {
        return 0.0;
    }

    vec2 drift = vec2(u_time * (0.012 + u_wind * 0.018), u_time * 0.006);
    vec2 uv = pos.xy * 0.00145 + drift;
    float n = FbmClouds(uv);
    float coverage = mix(0.46, 0.34, clamp(u_wind * 0.35, 0.0, 1.0));
    float density = smoothstep(coverage, 0.84, n) * height_shape;
    return density;
}

float HenyeyGreenstein(float cos_theta, float g) {
    float g2 = g * g;
    float denom = max(1.0 + g2 - 2.0 * g * cos_theta, 0.05);
    return (1.0 - g2) / (4.0 * 3.14159265 * pow(denom, 1.5));
}

void main() {
    // Reject foreground geometry using SceneDepth when available.
    if (u_has_depth > 0.5) {
        float raw_depth = texture(u_scene_depth, v_uv).r;
        if (raw_depth < 0.9990) {
            fragColor = vec4(0.0, 0.0, 0.0, 0.0);
            return;
        }
    }

    vec3 sun_dir = normalize(length(u_sun_dir) > 0.0001 ? u_sun_dir : vec3(0.4, 0.35, 0.847));

    // Reconstruct an upward-facing sky ray (GTA: SA Z-up).
    vec2 ndc = v_uv * 2.0 - 1.0;
    float aspect = max(u_resolution.x / max(u_resolution.y, 1.0), 0.1);
    vec3 ray_dir = normalize(vec3(ndc.x * aspect * 0.85, 1.0, max(ndc.y * 0.72 + 0.22, -0.35)));

    // Handle fly-through cleanly: camera below, inside, or above cloud slab.
    const float kBaseAlt = 140.0;
    const float kTopAlt = 340.0;
    float cam_z = u_cam_pos.z;
    float t_start = 0.0;
    float t_end = 0.0;

    if (abs(ray_dir.z) < 0.002) {
        // Near-horizon ray: trace only if already inside the slab.
        if (cam_z >= kBaseAlt && cam_z <= kTopAlt) {
            t_start = 20.0;
            t_end = 900.0;
        } else {
            fragColor = vec4(0.0, 0.0, 0.0, 0.0);
            return;
        }
    } else {
        float t0 = (kBaseAlt - cam_z) / ray_dir.z;
        float t1 = (kTopAlt - cam_z) / ray_dir.z;
        float t_min = min(t0, t1);
        float t_max = max(t0, t1);
        if (t_max <= 0.0) {
            fragColor = vec4(0.0, 0.0, 0.0, 0.0);
            return;
        }
        t_start = max(t_min, 0.0);
        t_end = min(t_max, max(u_far_clip * 2.5, 1400.0));
    }

    int steps = clamp(u_steps, 4, 32);
    float march_len = max(t_end - t_start, 1.0);
    float step_len = march_len / float(steps);
    float jitter = InterleavedGradientNoise(gl_FragCoord.xy, u_frame_index);

    float cos_theta = dot(ray_dir, sun_dir);
    float phase = mix(0.28, 1.25, clamp(HenyeyGreenstein(cos_theta, 0.62) * 0.42, 0.0, 1.0));
    float day_factor = smoothstep(-0.08, 0.30, sun_dir.z);
    vec3 lit_col = mix(u_sky_bottom * 0.65, u_sun_color * 1.15 + u_sky_top * 0.20, day_factor);
    vec3 shade_col = mix(u_sky_top * 0.35, u_sky_bottom * 0.72, 0.45);

    float transmittance = 1.0;
    vec3 accum = vec3(0.0);

    for (int i = 0; i < 32; ++i) {
        if (i >= steps || transmittance < 0.03) {
            break;
        }
        float t = t_start + (float(i) + jitter) * step_len;
        vec3 p = u_cam_pos + ray_dir * t;
        float d = SampleCloudDensity(p);
        if (d > 0.004) {
            // Single cheap directional light sample toward sun for self-shadowing.
            float light_d = SampleCloudDensity(p + sun_dir * 42.0);
            float beer = exp(-light_d * 2.4);
            vec3 sample_col = mix(shade_col, lit_col, beer * phase);

            float alpha_step = 1.0 - exp(-d * step_len * 0.0115);
            accum += transmittance * sample_col * alpha_step;
            transmittance *= (1.0 - alpha_step);
        }
    }

    float horizon_fade = smoothstep(-0.02, 0.16, abs(ray_dir.z));
    float alpha = clamp((1.0 - transmittance) * horizon_fade, 0.0, 0.92);
    fragColor = vec4(accum * horizon_fade, alpha);
}
