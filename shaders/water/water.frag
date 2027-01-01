// @snippet
// Reworked water shading hook (ES 1.00 compatible fragment hook)
// Dual-layer animated ripples, Schlick Fresnel (F0=0.02), crisp sun specular glint,
// and TBDR-safe depth absorption & clamped refraction using resolved SceneCopy textures.
{
    vec2 igfx_res = (u_igfxResolution.x > 1.0 && u_igfxResolution.y > 1.0)
                        ? u_igfxResolution
                        : vec2(2374.0, 1080.0);
    vec2 igfx_inv_res = 1.0 / igfx_res;
    vec2 igfx_screen_uv = clamp(gl_FragCoord.xy * igfx_inv_res, vec2(0.001), vec2(0.999));

    vec2 igfx_wave_coord = igfx_screen_uv * vec2(14.0, 9.0) + u_igfxCamPos.xy * 0.035;
#ifdef IGFX_HAS_OUT_TEX0
    igfx_wave_coord = Out_Tex0 * 6.5 + u_igfxCamPos.xy * 0.025;
#endif

    bool igfx_has_u = (u_igfxEnabled > 0.5);
    float igfx_wind_fac = igfx_has_u ? clamp(u_igfxWind, 0.0, 2.5) : 0.45;
    float igfx_t = igfx_has_u ? (u_igfxTime * (0.45 + igfx_wind_fac * 0.35)) : 0.0;
    vec3 igfx_sun_col = igfx_has_u ? u_igfxSunColor : vec3(1.0, 0.92, 0.78);
    vec3 igfx_amb_col = igfx_has_u ? u_igfxAmbientColor : vec3(0.28, 0.42, 0.60);
    vec3 igfx_sky_top = igfx_has_u ? u_igfxSkyTop : vec3(0.18, 0.52, 0.85);
    vec3 igfx_sky_bot = igfx_has_u ? u_igfxSkyBottom : vec3(0.58, 0.84, 0.95);
    vec3 igfx_raw_sun = igfx_has_u ? u_igfxSunDir : vec3(0.42, 0.35, 0.84);

        // Layer 1: primary swell ripples
        vec2 igfx_p1 = igfx_wave_coord * 1.35 + vec2(igfx_t * 0.31, igfx_t * 0.19);
        float igfx_h1x = cos(igfx_p1.x * 2.1 + sin(igfx_p1.y * 1.7 + igfx_t)) +
                         0.5 * cos(igfx_p1.x * 4.3 - igfx_p1.y * 2.9 + igfx_t * 1.4);
        float igfx_h1y = sin(igfx_p1.y * 2.3 + cos(igfx_p1.x * 1.9 - igfx_t * 0.8)) +
                         0.5 * sin(igfx_p1.y * 4.1 + igfx_p1.x * 3.1 - igfx_t * 1.2);

        // Layer 2: cross-propagating capillary ripples
        vec2 igfx_p2 = igfx_wave_coord * 2.75 + vec2(-igfx_t * 0.24, igfx_t * 0.37);
        float igfx_h2x = cos(igfx_p2.x * 2.7 - igfx_p2.y * 2.1 + igfx_t * 1.6) +
                         0.4 * sin(igfx_p2.x * 5.3 + igfx_t * 2.1);
        float igfx_h2y = sin(igfx_p2.y * 2.9 + igfx_p2.x * 2.3 - igfx_t * 1.5) +
                         0.4 * cos(igfx_p2.y * 5.1 - igfx_t * 1.9);

        float igfx_wave_amp = 0.055 + igfx_wind_fac * 0.032;
        vec2 igfx_ripple_grad = vec2(igfx_h1x + igfx_h2x * 0.65,
                                     igfx_h1y + igfx_h2y * 0.65) * igfx_wave_amp;
        vec3 igfx_normal = normalize(vec3(igfx_ripple_grad.x, igfx_ripple_grad.y, 1.0));

        // Approximate view ray in GTA: SA Z-up space for Fresnel and sun glint.
        vec2 igfx_ndc_xy = igfx_screen_uv * 2.0 - 1.0;
        vec3 igfx_view_dir = normalize(vec3(-igfx_ndc_xy.x * 0.55,
                                            -igfx_ndc_xy.y * 0.35 + 0.45,
                                            0.72));
        float igfx_ndotv = clamp(dot(igfx_normal, igfx_view_dir), 0.001, 1.0);

        // Schlick Fresnel (F0 = 0.02 for water)
        float igfx_fresnel = 0.02 + 0.98 * pow(1.0 - igfx_ndotv, 5.0);
        igfx_fresnel = clamp(igfx_fresnel, 0.02, 0.88);

        // Sky dome reflection
        vec3 igfx_refl_dir = reflect(-igfx_view_dir, igfx_normal);
        float igfx_sky_t = clamp(igfx_refl_dir.z * 0.85 + 0.15, 0.0, 1.0);
        vec3 igfx_sky_refl = mix(igfx_sky_bot, igfx_sky_top, igfx_sky_t);

        // Crisp sun specular glint + broader water sheen
        vec3 igfx_sun_dir = normalize(igfx_raw_sun + vec3(0.0, 0.0, 0.0001));
        vec3 igfx_half_vec = normalize(igfx_sun_dir + igfx_view_dir);
        float igfx_ndoth = max(dot(igfx_normal, igfx_half_vec), 0.0);
        float igfx_sun_elev = clamp(igfx_sun_dir.z * 3.0 + 0.15, 0.0, 1.0);
        float igfx_spec_crisp = pow(igfx_ndoth, 180.0) * 1.15;
        float igfx_spec_sheen = pow(igfx_ndoth, 28.0) * 0.10;
        vec3 igfx_specular = igfx_sun_col * ((igfx_spec_crisp + igfx_spec_sheen) * igfx_sun_elev);

        if (u_igfxHasDepthCopy > 0.5) {
            float igfx_zfar = max(u_igfxFarClip, 50.0);
            float igfx_bg_depth = texture2D(u_igfxSceneDepthCopy, igfx_screen_uv).r;
            float igfx_water_depth = gl_FragCoord.z;

            float igfx_bg_ndc = igfx_bg_depth * 2.0 - 1.0;
            float igfx_w_ndc = igfx_water_depth * 2.0 - 1.0;
            float igfx_bg_lin = (2.0 * 0.9 * igfx_zfar) /
                                max(igfx_zfar + 0.9 - igfx_bg_ndc * (igfx_zfar - 0.9), 0.0001);
            float igfx_w_lin = (2.0 * 0.9 * igfx_zfar) /
                               max(igfx_zfar + 0.9 - igfx_w_ndc * (igfx_zfar - 0.9), 0.0001);
            float igfx_thickness = max(igfx_bg_lin - igfx_w_lin, 0.0);

            // Gentle refraction UV offset clamped strictly inside screen bounds
            float igfx_refr_scale = clamp(u_igfxWaterRefraction, 0.0, 1.0) *
                                    clamp(igfx_thickness * 0.25, 0.0, 1.0);
            vec2 igfx_refr_uv = clamp(igfx_screen_uv + igfx_normal.xy * (0.018 * igfx_refr_scale),
                                      vec2(0.002),
                                      vec2(0.998));
            float igfx_refr_depth = texture2D(u_igfxSceneDepthCopy, igfx_refr_uv).r;
            if (igfx_refr_depth < igfx_water_depth) {
                igfx_refr_uv = igfx_screen_uv;
            }
            vec3 igfx_refract_col = texture2D(u_igfxSceneColorCopy, igfx_refr_uv).rgb;

            // Beer-Lambert-like absorption: SA turquoise shallows -> deep ocean blue
            vec3 igfx_shallow_col = mix(gl_FragColor.rgb,
                                        vec3(0.08, 0.38, 0.44) * max(igfx_sun_col, vec3(0.35)),
                                        0.55);
            vec3 igfx_light_floor = max(igfx_amb_col + igfx_sun_col * 0.35, vec3(0.25));
            vec3 igfx_deep_col = mix(gl_FragColor.rgb * 0.45,
                                     vec3(0.02, 0.11, 0.20) * igfx_light_floor,
                                     0.65);
            float igfx_absorb_t = 1.0 - exp(-igfx_thickness * 0.16);
            vec3 igfx_absorb_tint = mix(igfx_shallow_col, igfx_deep_col, clamp(igfx_absorb_t, 0.0, 1.0));

            vec3 igfx_underwater = mix(igfx_refract_col,
                                       igfx_absorb_tint,
                                       clamp(0.22 + igfx_absorb_t * 0.72, 0.0, 0.96));
            gl_FragColor.rgb = mix(igfx_underwater, igfx_sky_refl, igfx_fresnel) + igfx_specular;

            float igfx_shore_alpha = smoothstep(0.0, 0.45, igfx_thickness);
            gl_FragColor.a = clamp(max(gl_FragColor.a, 0.35) *
                                   mix(0.65, 1.0, igfx_shore_alpha) *
                                   clamp(u_igfxWaterAlpha, 0.25, 1.0),
                                   0.15,
                                   0.98);
        } else {
            // Clean degradation without SceneCopy depth/color sampling
            vec3 igfx_base_col = mix(gl_FragColor.rgb, vec3(0.04, 0.24, 0.38), 0.35);
            gl_FragColor.rgb = mix(igfx_base_col, igfx_sky_refl, igfx_fresnel * 0.72) + igfx_specular;
        }
}
