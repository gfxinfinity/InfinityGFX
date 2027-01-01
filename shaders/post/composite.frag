#version 300 es
precision highp float;

uniform sampler2D u_scene_tex;
uniform sampler2D u_bloom_tex;
uniform sampler2D u_depth_tex;
uniform sampler2D u_cloud_tex;
uniform sampler2D u_godray_tex;

uniform vec2 u_texel_size;
uniform float u_bloom_enabled;
uniform float u_bloom_intensity;
uniform float u_tone_mapping;
uniform float u_exposure;
uniform float u_warmth;
uniform float u_saturation;
uniform float u_fxaa;
uniform float u_has_depth;
uniform float u_has_clouds;
uniform float u_has_godrays;
uniform float u_godrays_strength;

uniform vec3 u_igfxFogColor;
uniform vec3 u_igfxSkyBottom;
uniform float u_igfxFarClip;
uniform float u_igfxFoggynessSF;
uniform float u_igfxSunGlare;
uniform float u_igfxUnderwaterness;

in vec2 v_uv;
out vec4 fragColor;

vec3 SanitizeColor(vec3 c) {
    bvec3 bad = bvec3(isnan(c.x) || isinf(c.x),
                      isnan(c.y) || isinf(c.y),
                      isnan(c.z) || isinf(c.z));
    c = mix(c, vec3(0.0), bad);
    return clamp(c, vec3(0.0), vec3(16.0));
}

float PerceptualLuma(vec3 rgb) {
    vec3 c = clamp(rgb, vec3(0.0), vec3(1.0));
    return dot(sqrt(c), vec3(0.299, 0.587, 0.114));
}

vec3 SampleSceneFXAA(vec2 uv, vec2 px) {
    vec3 c_m = SanitizeColor(texture(u_scene_tex, uv).rgb);
    if (u_fxaa <= 0.5) {
        return c_m;
    }

    vec3 c_nw = SanitizeColor(texture(u_scene_tex, uv + vec2(-px.x,  px.y)).rgb);
    vec3 c_ne = SanitizeColor(texture(u_scene_tex, uv + vec2( px.x,  px.y)).rgb);
    vec3 c_sw = SanitizeColor(texture(u_scene_tex, uv + vec2(-px.x, -px.y)).rgb);
    vec3 c_se = SanitizeColor(texture(u_scene_tex, uv + vec2( px.x, -px.y)).rgb);

    float l_m  = PerceptualLuma(c_m);
    float l_nw = PerceptualLuma(c_nw);
    float l_ne = PerceptualLuma(c_ne);
    float l_sw = PerceptualLuma(c_sw);
    float l_se = PerceptualLuma(c_se);

    float l_min = min(l_m, min(min(l_nw, l_ne), min(l_sw, l_se)));
    float l_max = max(l_m, max(max(l_nw, l_ne), max(l_sw, l_se)));
    float l_range = l_max - l_min;

    if (l_range < max(0.04, l_max * 0.125)) {
        return c_m;
    }

    vec2 dir;
    dir.x = -((l_nw + l_ne) - (l_sw + l_se));
    dir.y =  ((l_nw + l_sw) - (l_ne + l_se));

    float dir_reduce = max((l_nw + l_ne + l_sw + l_se) * 0.03125, 0.0078125);
    float rcp_dir_min = 1.0 / (min(abs(dir.x), abs(dir.y)) + dir_reduce);
    dir = clamp(dir * rcp_dir_min, vec2(-4.0), vec2(4.0)) * px;

    vec3 rgb_a = 0.5 * (
        SanitizeColor(texture(u_scene_tex, uv + dir * (1.0 / 3.0 - 0.5)).rgb) +
        SanitizeColor(texture(u_scene_tex, uv + dir * (2.0 / 3.0 - 0.5)).rgb));
    vec3 rgb_b = rgb_a * 0.5 + 0.25 * (
        SanitizeColor(texture(u_scene_tex, uv + dir * -0.5).rgb) +
        SanitizeColor(texture(u_scene_tex, uv + dir *  0.5).rgb));

    float l_b = PerceptualLuma(rgb_b);
    if (l_b < l_min || l_b > l_max) {
        return rgb_a;
    }
    return rgb_b;
}

vec3 ACESLite(vec3 x) {
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), vec3(0.0), vec3(1.0));
}

void main() {
    vec3 color = SampleSceneFXAA(v_uv, u_texel_size);

    float raw_depth = 1.0;
    if (u_has_depth > 0.5) {
        raw_depth = texture(u_depth_tex, v_uv).r;

        // Subtle atmospheric distance haze only on far geometry (never double-fog near/sky).
        if (raw_depth < 0.9995) {
            float z_near = 0.9;
            float z_far = max(u_igfxFarClip, 50.0);
            float ndc_z = raw_depth * 2.0 - 1.0;
            float linear_z = (2.0 * z_near * z_far) /
                             max(z_far + z_near - ndc_z * (z_far - z_near), 1e-4);

            float dist_norm = clamp((linear_z - z_far * 0.30) / max(z_far * 0.70, 1.0), 0.0, 1.0);
            float haze_amt = dist_norm * dist_norm *
                             clamp(0.08 + u_igfxFoggynessSF * 0.12, 0.0, 0.24);
            vec3 haze_col = mix(u_igfxFogColor, u_igfxSkyBottom, 0.35);
            color = mix(color, haze_col, haze_amt);

            if (u_igfxUnderwaterness > 0.01) {
                float uw_dist = clamp(linear_z / 80.0, 0.0, 1.0);
                vec3 uw_col = vec3(0.06, 0.24, 0.28);
                color = mix(color, uw_col, uw_dist * clamp(u_igfxUnderwaterness, 0.0, 1.0) * 0.22);
            }
        }
    }

    if (u_has_clouds > 0.5) {
        vec4 clouds = texture(u_cloud_tex, v_uv);
        float sky_mask = (u_has_depth > 0.5) ? smoothstep(0.998, 0.9998, raw_depth) : 1.0;
        color = mix(color, max(clouds.rgb, vec3(0.0)), clamp(clouds.a, 0.0, 1.0) * sky_mask);
    }

    if (u_has_godrays > 0.5) {
        vec3 godrays = SanitizeColor(texture(u_godray_tex, v_uv).rgb);
        color += godrays * max(u_godrays_strength, 0.0);
    }

    if (u_bloom_enabled > 0.5) {
        vec3 bloom = SanitizeColor(texture(u_bloom_tex, v_uv).rgb);
        float glare_boost = 1.0 + clamp(u_igfxSunGlare, 0.0, 2.0) * 0.10;
        color += bloom * (max(u_bloom_intensity, 0.0) * 0.25 * glare_boost);
    }

    // Convert RenderWare sRGB-like scene to linear before exposure, warmth, and ACES-lite.
    // Clamp away from 0.0 to avoid undefined pow(0.0, gamma) on strict Mali/Immortalis drivers.
    vec3 lin = pow(max(color, vec3(1e-5)), vec3(2.2));
    vec3 warm_mul = vec3(1.0 + u_warmth * 0.35,
                         1.0 + u_warmth * 0.08,
                         1.0 - u_warmth * 0.35);
    lin *= max(u_exposure, 0.05) * max(warm_mul, vec3(0.1));

    if (u_tone_mapping > 0.5) {
        const float kWhiteScale = 1.0 / 0.9806;
        vec3 mapped = ACESLite(lin * 0.80) * kWhiteScale;
        color = pow(max(clamp(mapped, vec3(0.0), vec3(1.0)), vec3(1e-5)), vec3(1.0 / 2.2));
    } else {
        color = pow(max(clamp(lin, vec3(0.0), vec3(1.0)), vec3(1e-5)), vec3(1.0 / 2.2));
    }

    float out_lum = dot(color, vec3(0.2126, 0.7152, 0.0722));
    color = clamp(mix(vec3(out_lum), color, u_saturation), vec3(0.0), vec3(1.0));

    // Subtle 8-bit dither to prevent gradient banding in dusk/dawn skies.
    float dither = (fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453) - 0.5) / 255.0;
    fragColor = vec4(clamp(color + dither, vec3(0.0), vec3(1.0)), 1.0);
}
