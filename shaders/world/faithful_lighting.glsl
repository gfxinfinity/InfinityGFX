// @snippet
// Faithful San Andreas lighting enhancement (ES 1.00 compatible fragment hook).
// Uses live u_igfx* uniforms when uploaded; falls back cleanly to faithful
// daylight/atmosphere defaults so patched world/vehicle/ped shaders always light up.
// Strictly skips transparent / alpha-blended / additive quads so invisible sprite
// triangles (headlight cones, foliage cards, dust, coronas) never light up.
{
    if (gl_FragColor.a > 0.90) {
        bool igfx_has_uniforms = (u_igfxEnabled > 0.5);
        vec3 igfx_sun_col = igfx_has_uniforms ? u_igfxSunColor : vec3(1.0, 0.91, 0.76);
        vec3 igfx_amb_col = igfx_has_uniforms ? u_igfxAmbientColor : vec3(0.32, 0.42, 0.62);
        vec3 igfx_fog_col = igfx_has_uniforms ? u_igfxFogColor : vec3(0.62, 0.78, 0.88);
        float igfx_sun_elev = igfx_has_uniforms ? clamp(u_igfxSunDir.z * 2.2 + 0.2, 0.0, 1.0) : 0.78;

        vec3 igfx_col = max(gl_FragColor.rgb, vec3(0.0));
        float igfx_luma = dot(igfx_col, vec3(0.299, 0.587, 0.114));

        // Fade out enhancement on heavily fogged or sky pixels to avoid double-fogging.
        float igfx_fog_dist = length(igfx_col - igfx_fog_col);
        float igfx_fog_fade = smoothstep(0.05, 0.26, igfx_fog_dist);

        // Hemisphere ambient: cool sky fill in shadowed midtones + warm ground bounce.
        vec3 igfx_sky_amb = mix(igfx_amb_col, vec3(0.42, 0.54, 0.78), 0.42);
        vec3 igfx_ground_amb = igfx_amb_col * vec3(1.14, 1.00, 0.84);
        vec3 igfx_hemi = mix(igfx_ground_amb, igfx_sky_amb, 0.50);
        // Keep very dark sky pure while gently lifting CJ, peds, and dark street details.
        float igfx_shadow_mask = (1.0 - smoothstep(0.16, 0.68, igfx_luma)) *
                                 smoothstep(0.012, 0.085, igfx_luma);
        igfx_col += igfx_col * igfx_hemi * (0.40 * igfx_shadow_mask * igfx_fog_fade);

        // Warm sun rim + specular lift on bright opaque surfaces and vehicle paint.
        float igfx_rim_mask = smoothstep(0.30, 0.76, igfx_luma) *
                              (1.0 - smoothstep(0.84, 1.0, igfx_luma));
        float igfx_luma_c = clamp(igfx_luma, 0.0, 1.0);
        float igfx_spec_mask = (igfx_luma_c * igfx_luma_c * igfx_luma_c) *
                               smoothstep(0.50, 0.92, igfx_luma);

        vec3 igfx_warm_sun = mix(igfx_sun_col, vec3(1.0, 0.88, 0.68), 0.40);
        igfx_col += igfx_warm_sun * (0.13 * igfx_rim_mask * igfx_sun_elev * igfx_fog_fade);
        igfx_col += igfx_sun_col * (0.18 * igfx_spec_mask * igfx_sun_elev * igfx_fog_fade);

        // Subtle rich contrast on world albedo (keeps classic SA palette faithful).
        igfx_col = mix(igfx_col, igfx_col * igfx_col * (3.0 - 2.0 * igfx_col), 0.20 * igfx_fog_fade);

        gl_FragColor.rgb = igfx_col;
    }
}
