// @snippet
// Wind & weather-driven vegetation vertex sway with optional proximity bend (ES 1.00 compatible)
{
    if (u_igfxEnabled > 0.5 && u_igfxWindStrength > 0.001) {
        vec3 igfx_obj_pos = gl_Position.xyz;
        float igfx_height_w = clamp(fract(gl_Position.y * 0.25) * 0.65, 0.0, 1.0);
#ifdef IGFX_HAS_POSITION
        igfx_obj_pos = Position.xyz;
        igfx_height_w = clamp(Position.z * 0.45, 0.0, 1.0);
#endif
#ifdef IGFX_HAS_TEXCOORD0
        // RenderWare plant/foliage cards anchor roots at V=1 and sway tips at V=0.
        igfx_height_w = clamp(1.0 - fract(TexCoord0.y), 0.0, 1.0);
#endif
        igfx_height_w = igfx_height_w * igfx_height_w;

        float igfx_wind_amp = clamp(u_igfxWind, 0.0, 3.0) * clamp(u_igfxWindStrength, 0.0, 2.0);
        float igfx_phase = igfx_obj_pos.x * 0.73 + igfx_obj_pos.y * 0.61 + u_igfxCamPos.x * 0.05;
        float igfx_t = u_igfxTime * (1.6 + igfx_wind_amp * 0.85);

        float igfx_gust = sin(igfx_t + igfx_phase) * 0.65 +
                          sin(igfx_t * 2.13 + igfx_phase * 1.7) * 0.35;
        float igfx_flutter = cos(igfx_t * 3.4 + igfx_obj_pos.x * 1.9 - igfx_obj_pos.y * 1.4) * 0.25;

        vec2 igfx_sway = vec2(igfx_gust + igfx_flutter,
                              igfx_gust * 0.55 - igfx_flutter) *
                         (0.045 * igfx_wind_amp * igfx_height_w);

        if (u_igfxProximityBend > 0.5) {
            vec2 igfx_delta = igfx_obj_pos.xy - u_igfxCamPos.xy;
            float igfx_dist2 = dot(igfx_delta, igfx_delta);
            float igfx_dist = sqrt(max(igfx_dist2, 0.0001));
            float igfx_push = (1.0 - smoothstep(0.4, 3.2, igfx_dist)) * igfx_height_w;
            vec2 igfx_push_dir = (igfx_dist > 0.02) ? (igfx_delta / igfx_dist) : vec2(1.0, 0.0);
            igfx_sway += igfx_push_dir * (0.14 * igfx_push);
        }

        igfx_sway = clamp(igfx_sway, vec2(-0.35), vec2(0.35));
        gl_Position.x += igfx_sway.x;
        gl_Position.y += igfx_sway.y * 0.35;
    }
}
