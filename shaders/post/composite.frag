#version 300 es
precision highp float;

uniform sampler2D u_scene_tex;
uniform sampler2D u_bloom_tex;
uniform sampler2D u_mist_tex;
uniform sampler2D u_depth_tex;
uniform sampler2D u_cloud_tex;
uniform sampler2D u_godray_tex;

uniform vec2 u_texel_size;
uniform float u_bloom_enabled;
uniform float u_bloom_intensity;
uniform float u_mist_intensity;
uniform float u_tone_mapping;
uniform float u_exposure;
uniform float u_warmth;
uniform float u_saturation;
uniform float u_contrast;
uniform float u_vignette;
uniform float u_split_tone;
uniform float u_fxaa;
uniform float u_has_depth;
uniform float u_has_clouds;
uniform float u_has_godrays;
uniform float u_has_mist;
uniform float u_godrays_strength;

uniform vec3 u_igfxSunDir;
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

    // Compute smooth time-of-day factors from live CTimeCycle sun elevation (GTA: SA Z-up).
    float sun_len = length(u_igfxSunDir);
    float sun_elev = (sun_len > 0.01) ? (u_igfxSunDir.z / sun_len) : -0.2;
    float night_t = 1.0 - smoothstep(-0.12, 0.14, sun_elev);
    float g_dist = (sun_elev - 0.14) / 0.18;
    float golden_t = exp(-(g_dist * g_dist));

    if (u_bloom_enabled > 0.5) {
        float glare_boost = 1.0 + clamp(u_igfxSunGlare, 0.0, 2.0) * 0.14;
        // Tight lamp core glow (BloomMip 0) — restrained so there's zero hard yellow ring.
        vec3 bloom = SanitizeColor(texture(u_bloom_tex, v_uv).rgb);
        // Gently soften harsh pure-yellow GTA:SA streetlamp coronas into creamy warm light.
        float bloom_luma = dot(bloom, vec3(0.2126, 0.7152, 0.0722));
        bloom = mix(bloom, vec3(bloom_luma) * vec3(1.12, 0.96, 0.78), 0.35);
        bloom = bloom / (1.0 + bloom * 1.25);
        vec3 tight_glow = bloom * (max(u_bloom_intensity, 0.0) * 0.14 * glare_boost);

        // Wide velvety atmospheric light scattering haze (BloomMip 3) — controlled live
        // by the Mist Intensity slider in the InfinityGFX menu.
        vec3 mist_glow = vec3(0.0);
        if (u_has_mist > 0.5 && u_mist_intensity > 0.001) {
            vec3 mist = SanitizeColor(texture(u_mist_tex, v_uv).rgb);
            float mist_luma = dot(mist, vec3(0.2126, 0.7152, 0.0722));
            vec3 night_tint = vec3(1.16, 0.94, 0.68);
            vec3 golden_tint = vec3(1.24, 0.92, 0.60);
            vec3 day_tint = vec3(1.04, 1.00, 0.92);
            vec3 mist_tint = mix(day_tint, night_tint, night_t);
            mist_tint = mix(mist_tint, golden_tint, golden_t * 0.75);
            vec3 creamy_mist = mix(mist, vec3(mist_luma) * mist_tint, 0.62);
            creamy_mist = creamy_mist / (1.0 + creamy_mist * 0.70);
            float mist_gain = mix(0.42, 0.72, night_t) + golden_t * 0.18;
            mist_glow = creamy_mist * (max(u_mist_intensity, 0.0) * mist_gain * glare_boost);
        }

        color += tight_glow + mist_glow;
    }

    // No unsharp masking here so low-res GTA:SA textures (moon, distant signs) stay smooth.

    // Convert RenderWare sRGB-like scene to linear before exposure, grading, and ACES-lite.
    // Clamp away from 0.0 to avoid undefined pow(0.0, gamma) on strict Mali/Immortalis drivers.
    vec3 lin = pow(max(color, vec3(1e-5)), vec3(2.2));
    vec3 warm_mul = vec3(1.0 + u_warmth * 0.50,
                         1.0 + u_warmth * 0.14,
                         1.0 - u_warmth * 0.42);
    lin *= max(u_exposure, 0.05) * max(warm_mul, vec3(0.15));

    // Time-of-day split-tone grading:
    // - Night: deep slate-blue moonlight shadows + warm amber streetlamp highlights.
    // - Golden hour (dawn/sunset): classic PS2 San Andreas amber-orange warmth.
    // - Midday: crisp California sunlight with balanced natural shadows.
    float lin_lum = dot(lin, vec3(0.2126, 0.7152, 0.0722));
    float shadow_t = 1.0 - smoothstep(0.012, 0.24, lin_lum);
    float highlight_t = smoothstep(0.22, 0.95, lin_lum);

    vec3 shadow_night = vec3(0.84, 0.93, 1.15);
    vec3 shadow_day = vec3(0.95, 0.98, 1.03);
    vec3 shadow_golden = vec3(0.98, 0.90, 0.86);
    vec3 cool_shadow = mix(shadow_day, shadow_night, night_t);
    cool_shadow = mix(cool_shadow, shadow_golden, golden_t * 0.65);

    vec3 high_night = vec3(1.14, 1.01, 0.82);
    vec3 high_day = vec3(1.06, 1.02, 0.95);
    vec3 high_golden = vec3(1.22, 0.98, 0.76);
    vec3 warm_high = mix(high_day, high_night, night_t);
    warm_high = mix(warm_high, high_golden, golden_t * 0.80);

    float st_scale = clamp(u_split_tone, 0.0, 2.0);
    float shadow_strength_tod = (mix(0.22, 0.46, night_t) + golden_t * 0.14) * st_scale;
    float high_strength_tod = (mix(0.28, 0.44, night_t) + golden_t * 0.22) * st_scale;
    lin *= mix(vec3(1.0), cool_shadow, clamp(shadow_t * shadow_strength_tod, 0.0, 1.0));
    lin *= mix(vec3(1.0), warm_high, clamp(highlight_t * high_strength_tod, 0.0, 1.0));

    // Subtle warm golden-hour atmospheric lift without washing out daytime skies.
    lin *= mix(vec3(1.0), vec3(1.08, 0.99, 0.88), golden_t * 0.45);

    if (u_tone_mapping > 0.5) {
        // Filmic ACES-lite curve keeping deep blacks and silky rolled-off highlights.
        const float kWhiteScale = 1.0 / 0.965;
        vec3 mapped = ACESLite(lin * 1.00) * kWhiteScale;
        color = pow(max(clamp(mapped, vec3(0.0), vec3(1.0)), vec3(1e-5)), vec3(1.0 / 2.2));
    } else {
        color = pow(max(clamp(lin, vec3(0.0), vec3(1.0)), vec3(1e-5)), vec3(1.0 / 2.2));
    }

    // Subtle filmic toe / contrast controlled live by the Contrast slider.
    color = mix(color, color * color * (3.0 - 2.0 * color), clamp(u_contrast, 0.0, 0.5));

    float out_lum = dot(color, vec3(0.2126, 0.7152, 0.0722));
    color = clamp(mix(vec3(out_lum), color, u_saturation * 1.06), vec3(0.0), vec3(1.0));

    // Gentle vignette controlled live by the Vignette slider.
    vec2 vig_uv = v_uv * 2.0 - 1.0;
    float vig = 1.0 - dot(vig_uv, vig_uv) * clamp(u_vignette, 0.0, 0.5);
    color *= clamp(vig, 0.65, 1.0);

    // Stronger triangular-like dither to wipe out any 8-bit banding in night fog/glow.
    float n1 = fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453);
    float n2 = fract(sin(dot(gl_FragCoord.xy + vec2(37.1, 17.3), vec2(12.9898, 78.233))) * 43758.5453);
    float dither = (n1 + n2 - 1.0) * (2.0 / 255.0);
    fragColor = vec4(clamp(color + dither, vec3(0.0), vec3(1.0)), 1.0);
}
