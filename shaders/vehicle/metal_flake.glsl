// @snippet
// InfinityGFX — Metallic Flake Car Paint (ES 1.00 compatible fragment hook).
// Injected ONLY into ShaderKind::Vehicle by RQShader::BuildSource.
// Adds dual-scale micro metallic flake sparkle, pearlescent two-tone flip-flop
// tint, and crisp clearcoat Fresnel sheen while keeping dark tires/glass clean.
// Strictly skips transparent / additive sprite quads (alpha <= 0.92).
{
    if (gl_FragColor.a > 0.985) {
        bool igfx_veh_u = (u_igfxEnabled > 0.5);
        vec3 igfx_sun_col = igfx_veh_u ? u_igfxSunColor : vec3(1.0, 0.92, 0.78);
        vec3 igfx_sun_dir = igfx_veh_u ? normalize(u_igfxSunDir + vec3(0.0, 0.0, 0.0001))
                                       : normalize(vec3(0.42, 0.35, 0.84));
        float igfx_sun_elev = clamp(igfx_sun_dir.z * 2.0 + 0.35, 0.25, 1.0);

        vec3 igfx_base = max(gl_FragColor.rgb, vec3(0.0));
        float igfx_luma = dot(igfx_base, vec3(0.299, 0.587, 0.114));
        float igfx_max_c = max(igfx_base.r, max(igfx_base.g, igfx_base.b));
        float igfx_min_c = min(igfx_base.r, min(igfx_base.g, igfx_base.b));
        float igfx_chroma = igfx_max_c - igfx_min_c;

        // Gate flakes strictly onto painted bodywork (skip pitch-black tires, shadows, and flat chrome).
        float igfx_paint_mask = smoothstep(0.08, 0.24, igfx_luma) *
                                (1.0 - smoothstep(0.88, 1.0, igfx_luma) * 0.45);
        float igfx_color_boost = mix(0.65, 1.0, smoothstep(0.04, 0.22, igfx_chroma));

        // Dual-scale procedural micro metal-flake sparkle in screen space.
        vec2 igfx_p_fine = floor(gl_FragCoord.xy * 0.70);
        vec2 igfx_p_coarse = floor(gl_FragCoord.xy * 0.36);
        float igfx_h1 = fract(sin(dot(igfx_p_fine, vec2(127.1, 311.7))) * 43758.5453);
        float igfx_h2 = fract(sin(dot(igfx_p_coarse, vec2(269.5, 183.3))) * 43758.5453);
        float igfx_sparkle = smoothstep(0.82, 0.985, igfx_h1) * 0.80 +
                             smoothstep(0.86, 0.992, igfx_h2) * 0.65;

        // Subtle shimmer tied to pixel position for convincing metallic depth (day & night lamps).
        float igfx_shimmer = 0.55 + 0.45 * sin(gl_FragCoord.x * 0.022 + gl_FragCoord.y * 0.015 + igfx_h1 * 6.283);
        vec3 igfx_flake_col = mix(igfx_base * 1.65, igfx_sun_col, 0.48);
        float igfx_light_fac = max(igfx_sun_elev, 0.42);
        vec3 igfx_flakes = igfx_flake_col * (igfx_sparkle * igfx_shimmer * 0.38 * igfx_paint_mask * igfx_color_boost * igfx_light_fac);

        // Pearlescent two-tone flip-flop tint across body curves.
        float igfx_flip = clamp(gl_FragCoord.y * 0.0009, 0.0, 1.0);
        vec3 igfx_pearl_tint = mix(vec3(0.88, 0.97, 1.16), vec3(1.16, 1.00, 0.84), igfx_flip);
        vec3 igfx_coated = mix(igfx_base, igfx_base * igfx_pearl_tint, 0.36 * igfx_paint_mask);

        // Clearcoat Fresnel sheen & crisp automotive specular lift.
        float igfx_luma_c = clamp(igfx_luma, 0.0, 1.0);
        float igfx_coat_spec = (igfx_luma_c * igfx_luma_c * igfx_luma_c * igfx_luma_c) * 0.28;
        float igfx_coat_rim = smoothstep(0.24, 0.72, igfx_luma_c) *
                              (1.0 - smoothstep(0.82, 1.0, igfx_luma_c)) * 0.12;
        vec3 igfx_clearcoat = igfx_sun_col * ((igfx_coat_spec + igfx_coat_rim) * igfx_light_fac * igfx_paint_mask);

        // Deeper metallic base contrast + clearcoat + micro flakes (strictly multiplicative base).
        igfx_coated = mix(igfx_coated, igfx_coated * igfx_coated * (3.0 - 2.0 * igfx_coated), 0.22 * igfx_paint_mask);
        gl_FragColor.rgb = igfx_coated + igfx_clearcoat + igfx_flakes;
    }
}
