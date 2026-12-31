// @snippet
// InfinityGFX M4 — 9-tap (3x3) PCF soft directional shadow lookup with
// slope-scaled bias and smooth distance fade-out (75% - 100% of shadow distance).
// Compatible with GLSL ES 1.00 when injected into patched World/Vehicle/Ped shaders.
{
    if (u_igfxEnabled > 0.5 && u_igfxHasShadowMap > 0.5 && u_igfxShadowStrength > 0.001) {
        vec4 igfx_shadow_clip = u_igfxShadowVP * vec4(igfx_world_pos, 1.0);
        if (igfx_shadow_clip.w > 0.0001) {
            vec3 igfx_shadow_ndc = igfx_shadow_clip.xyz / igfx_shadow_clip.w;
            vec3 igfx_shadow_uv = igfx_shadow_ndc * 0.5 + 0.5;

            if (igfx_shadow_uv.x > 0.0 && igfx_shadow_uv.x < 1.0 &&
                igfx_shadow_uv.y > 0.0 && igfx_shadow_uv.y < 1.0 &&
                igfx_shadow_uv.z > 0.0 && igfx_shadow_uv.z < 1.0) {
                float igfx_ndotl = clamp(dot(normalize(igfx_world_normal), normalize(u_igfxSunDir)), 0.0, 1.0);
                float igfx_bias = max(0.0025 * (1.0 - igfx_ndotl), 0.0006);
                float igfx_texel = 1.0 / max(u_igfxShadowResolution, 1.0);

                float igfx_lit = 0.0;
                for (int igfx_sy = -1; igfx_sy <= 1; ++igfx_sy) {
                    for (int igfx_sx = -1; igfx_sx <= 1; ++igfx_sx) {
                        vec2 igfx_off = vec2(float(igfx_sx), float(igfx_sy)) * igfx_texel;
                        float igfx_depth = texture2D(u_igfxShadowMap, igfx_shadow_uv.xy + igfx_off).r;
                        igfx_lit += (igfx_shadow_uv.z - igfx_bias <= igfx_depth) ? 1.0 : 0.0;
                    }
                }
                igfx_lit *= (1.0 / 9.0);

                float igfx_cam_dist = length(igfx_world_pos - u_igfxCamPos);
                float igfx_fade_start = u_igfxShadowDistance * 0.75;
                float igfx_dist_fade = 1.0 - clamp(
                    (igfx_cam_dist - igfx_fade_start) / max(u_igfxShadowDistance - igfx_fade_start, 0.001),
                    0.0, 1.0);

                float igfx_shadow_factor = mix(1.0, mix(1.0 - u_igfxShadowStrength, 1.0, igfx_lit), igfx_dist_fade);
                gl_FragColor.rgb *= igfx_shadow_factor;
            }
        }
    }
}
