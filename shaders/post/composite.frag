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
uniform float u_clouds_live;
uniform int u_cloud_steps;
uniform float u_has_godrays;
uniform float u_has_mist;
uniform float u_godrays_strength;

uniform vec3 u_igfxSunDir;
uniform vec3 u_igfxSunColor;
uniform vec3 u_igfxSkyTop;
uniform vec3 u_igfxFogColor;
uniform vec3 u_igfxSkyBottom;
uniform vec3 u_igfxCamPos;
uniform float u_igfxTime;
uniform float u_igfxWind;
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

float CloudHash(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float CloudNoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = CloudHash(i);
    float b = CloudHash(i + vec2(1.0, 0.0));
    float c = CloudHash(i + vec2(0.0, 1.0));
    float d = CloudHash(i + vec2(1.0, 1.0));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

float CloudFbm(vec2 p, int octaves) {
    float v = 0.0;
    float amp = 0.5;
    mat2 rot = mat2(0.80, 0.60, -0.60, 0.80);
    for (int i = 0; i < 6; ++i) {
        if (i >= octaves) {
            break;
        }
        v += amp * CloudNoise(p);
        p = rot * p * 2.03 + vec2(1.7, 9.2);
        amp *= 0.5;
    }
    return v;
}

// Live sky-only volumetric clouds for GraphicsThread when SceneDepth isn't attached.
// Uses a strict color + 4-neighbor flatness sky test so clouds ONLY appear on smooth
// open sky (never on buildings, trees, roads, HUD, or faint alpha-blended polygons).
float RawSkyMatch(vec3 col, float night_t, float golden_t) {
    // Daytime vibrant blue/cyan sky (San Andreas classic sky).
    float blue_excess = col.b - col.r;
    float is_blue_sky = smoothstep(0.16, 0.34, blue_excess) *
                        smoothstep(0.38, 0.62, col.b) *
                        (1.0 - night_t);

    // Golden-hour dawn/sunset warm sky (high red/orange, low blue).
    float warm_excess = col.r - col.b;
    float is_sunset_sky = golden_t *
                          smoothstep(0.12, 0.32, warm_excess) *
                          smoothstep(0.42, 0.68, col.r);

    return clamp(max(is_blue_sky, is_sunset_sky), 0.0, 1.0);
}

float ComputeSkyMask(vec3 col, vec2 uv, vec2 px, float night_t, float golden_t) {
    // Never paint fake 2D clouds on deep night skies — avoids amplifying faint
    // low-poly GTA:SA night sky/cloud quads or dark silhouettes into white wedges.
    if (night_t > 0.85) {
        return 0.0;
    }

    float horiz_fade = smoothstep(0.54, 0.72, uv.y);
    if (horiz_fade <= 0.001) {
        return 0.0;
    }

    float center_match = RawSkyMatch(col, night_t, golden_t);
    if (center_match <= 0.01) {
        return 0.0;
    }

    // 4-neighbor local sky flatness test (radius = 2 px) so edges of trees, lamps,
    // HUD icons, and faint geometric triangles are cleanly rejected.
    vec2 step_uv = px * 2.5;
    vec3 c_n = texture(u_scene_tex, clamp(uv + vec2(0.0, step_uv.y), 0.0, 1.0)).rgb;
    vec3 c_s = texture(u_scene_tex, clamp(uv - vec2(0.0, step_uv.y), 0.0, 1.0)).rgb;
    vec3 c_e = texture(u_scene_tex, clamp(uv + vec2(step_uv.x, 0.0), 0.0, 1.0)).rgb;
    vec3 c_w = texture(u_scene_tex, clamp(uv - vec2(step_uv.x, 0.0), 0.0, 1.0)).rgb;

    float max_diff = max(max(length(col - c_n), length(col - c_s)),
                         max(length(col - c_e), length(col - c_w)));
    float flat_sky = 1.0 - smoothstep(0.04, 0.14, max_diff);

    float neighbor_match = min(min(RawSkyMatch(c_n, night_t, golden_t),
                                   RawSkyMatch(c_s, night_t, golden_t)),
                               min(RawSkyMatch(c_e, night_t, golden_t),
                                   RawSkyMatch(c_w, night_t, golden_t)));

    return clamp(min(center_match, neighbor_match) * flat_sky * horiz_fade * (1.0 - night_t), 0.0, 1.0);
}

vec4 EvalLiveVolumetricClouds(vec2 uv, vec3 sun_dir, vec3 sun_col, vec3 sky_top, float night_t, float golden_t) {
    // Project upper-hemisphere sky ray onto a curved cloud dome so clouds look 3D and deep.
    vec2 p = uv * 2.0 - 1.0;
    float elev = max(uv.y - 0.34, 0.10);
    float inv_elev = 1.0 / elev;
    vec2 dome_uv = vec2(p.x * inv_elev * 0.85, inv_elev * 0.55);

    // Wrap time & camera offset safely to preserve FP precision at late game hours.
    float wrapped_t = mod(u_igfxTime, 3600.0);
    float wind = clamp(u_igfxWind, 0.10, 2.5);
    float drift_t = wrapped_t * (0.012 + wind * 0.010);
    vec2 cam_off = mod(u_igfxCamPos.xy * 0.0002, 100.0);
    vec2 cloud_uv = dome_uv + cam_off + vec2(drift_t, drift_t * 0.35);

    int octaves = clamp(u_cloud_steps / 4, 3, 6);
    float base = CloudFbm(cloud_uv * 1.10, octaves);
    float detail = CloudFbm(cloud_uv * 2.65 + vec2(drift_t * 0.40, -drift_t * 0.18), max(octaves - 2, 2));
    float shape = mix(base, detail, 0.30);

    float coverage = mix(0.48, 0.40, clamp(wind * 0.35, 0.0, 1.0));
    float density = smoothstep(coverage, 0.86, shape);
    if (density <= 0.002) {
        return vec4(0.0);
    }

    // Directional self-shadowing sample toward the sun for sculpted silver-lining edges.
    vec2 sun_off = normalize(vec2(sun_dir.x, max(sun_dir.y, 0.25))) * 0.14;
    float light_sample = CloudFbm((cloud_uv + sun_off) * 1.10, max(octaves - 1, 2));
    float shadow = clamp(1.0 - smoothstep(0.32, 0.82, light_sample) * 0.80, 0.28, 1.0);
    float sv = clamp(1.0 - density * 0.7, 0.0, 1.0);
    float silver = (sv * sv) * (1.0 - night_t * 0.85);

    // Time-of-day cloud lighting (crisp white/slate day, amber-orange sunset).
    vec3 lit_day = mix(vec3(0.95, 0.96, 0.99), sun_col * 1.12, 0.30);
    vec3 shade_day = mix(vec3(0.55, 0.64, 0.76), sky_top * 0.80, 0.40);
    vec3 lit_golden = vec3(1.16, 0.78, 0.48);
    vec3 shade_golden = vec3(0.46, 0.34, 0.42);

    vec3 lit_col = mix(lit_day, lit_golden, golden_t * 0.85);
    vec3 shade_col = mix(shade_day, shade_golden, golden_t * 0.80);

    vec3 cloud_col = mix(shade_col, lit_col, shadow);
    cloud_col += mix(sun_col, lit_golden, golden_t) * (silver * 0.22);

    float horizon_soft = smoothstep(0.54, 0.74, uv.y);
    float alpha = clamp(density * 0.78 * horizon_soft * (1.0 - night_t), 0.0, 0.82);
    return vec4(cloud_col, alpha);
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

    // Compute smooth time-of-day factors directly from GTA:SA's 24h game clock
    // (avoids mistaking the moon vector for daytime sunlight inside CTimeCycle).
    float game_hour = mod(u_igfxTime / 3600.0, 24.0);
    float sun_len = length(u_igfxSunDir);
    // Night: ~20:30 - 05:30; Golden hour: ~05:30 - 07:30 and ~17:30 - 20:30.
    float dusk_n = smoothstep(19.5, 21.0, game_hour);
    float dawn_n = 1.0 - smoothstep(5.0, 6.5, game_hour);
    float night_t = clamp(max(dusk_n, dawn_n), 0.0, 1.0);
    float g_dawn = exp(-((game_hour - 6.5) * (game_hour - 6.5)) / 1.8);
    float g_dusk = exp(-((game_hour - 18.8) * (game_hour - 18.8)) / 2.2);
    float golden_t = clamp(max(g_dawn, g_dusk), 0.0, 1.0);

    if (u_has_clouds > 0.5) {
        vec4 clouds = texture(u_cloud_tex, v_uv);
        float sky_mask = (u_has_depth > 0.5) ? smoothstep(0.998, 0.9998, raw_depth) : 1.0;
        color = mix(color, max(clouds.rgb, vec3(0.0)), clamp(clouds.a, 0.0, 1.0) * sky_mask);
    } else if (u_clouds_live > 0.5) {
        vec3 sun_n = (sun_len > 0.01) ? (u_igfxSunDir / sun_len) : vec3(0.4, 0.35, 0.84);
        float sky_mask = ComputeSkyMask(color, v_uv, u_texel_size, night_t, golden_t);
        if (sky_mask > 0.01) {
            vec4 clouds = EvalLiveVolumetricClouds(v_uv, sun_n, u_igfxSunColor, u_igfxSkyTop, night_t, golden_t);
            color = mix(color, max(clouds.rgb, vec3(0.0)), clouds.a * sky_mask);
        }
    }

    if (u_has_godrays > 0.5) {
        vec3 godrays = SanitizeColor(texture(u_godray_tex, v_uv).rgb);
        color += godrays * max(u_godrays_strength, 0.0);
    }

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
