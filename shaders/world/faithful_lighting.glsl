// @snippet
// Faithful San Andreas lighting enhancement (ES 1.00 compatible fragment hook)
{
    if (u_igfxEnabled > 0.5) {
        vec3 igfx_col = max(gl_FragColor.rgb, vec3(0.0));
        float igfx_luma = dot(igfx_col, vec3(0.299, 0.587, 0.114));

        // Fade out enhancement on heavily fogged or sky pixels to avoid double-fogging.
        float igfx_fog_dist = length(igfx_col - u_igfxFogColor);
        float igfx_fog_fade = smoothstep(0.04, 0.24, igfx_fog_dist);

        // Subtle hemisphere ambient: warm ground bounce + cool sky fill in shadowed tones.
        vec3 igfx_sky_amb = mix(u_igfxAmbientColor, vec3(0.42, 0.52, 0.70), 0.35);
        vec3 igfx_ground_amb = u_igfxAmbientColor * vec3(1.06, 0.98, 0.88);
        vec3 igfx_hemi = mix(igfx_ground_amb, igfx_sky_amb, 0.45);
        float igfx_shadow_mask = (1.0 - smoothstep(0.14, 0.70, igfx_luma)) *
                                 smoothstep(0.015, 0.08, igfx_luma);
        igfx_col += igfx_col * igfx_hemi * (0.14 * igfx_shadow_mask * igfx_fog_fade);

        // Warm sun rim + gentle specular lift for daytime surfaces and vehicle gloss.
        float igfx_sun_elev = clamp(u_igfxSunDir.z * 2.2 + 0.2, 0.0, 1.0);
        float igfx_rim_mask = smoothstep(0.32, 0.78, igfx_luma) *
                              (1.0 - smoothstep(0.82, 1.0, igfx_luma));
        float igfx_luma_c = clamp(igfx_luma, 0.0, 1.0);
        float igfx_spec_mask = (igfx_luma_c * igfx_luma_c * igfx_luma_c) *
                               smoothstep(0.55, 0.95, igfx_luma);

        vec3 igfx_warm_sun = mix(u_igfxSunColor, vec3(1.0, 0.90, 0.74), 0.35);
        igfx_col += igfx_warm_sun * (0.045 * igfx_rim_mask * igfx_sun_elev * igfx_fog_fade);
        igfx_col += u_igfxSunColor * (0.075 * igfx_spec_mask * igfx_sun_elev * igfx_fog_fade);

        gl_FragColor.rgb = igfx_col;
    }
}
