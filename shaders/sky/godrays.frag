#version 300 es
precision highp float;

// InfinityGFX M5 — Half-res depth-aware radial sun god rays.
// Samples SceneColor masked by SceneDepth sky test along rays toward projected sun UV.

in vec2 v_uv;
out vec4 fragColor;

uniform sampler2D u_scene_color;
uniform sampler2D u_scene_depth;
uniform float u_has_depth;

uniform vec2 u_sun_screen_uv;
uniform float u_sun_visibility;
uniform vec3 u_sun_color;
uniform float u_strength;
uniform float u_density;
uniform float u_decay;

void main() {
    if (u_sun_visibility <= 0.002 || u_strength <= 0.001) {
        fragColor = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }

    const int kSamples = 16;
    vec2 delta = (v_uv - u_sun_screen_uv) * (u_density / float(kSamples));
    // Clamp extreme rays when sun is far offscreen.
    float delta_len = length(delta);
    if (delta_len > 0.045) {
        delta *= (0.045 / delta_len);
    }

    vec2 uv = v_uv;
    float illumination_decay = 1.0;
    vec3 accum = vec3(0.0);

    for (int i = 0; i < kSamples; ++i) {
        uv -= delta;
        if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0) {
            illumination_decay *= u_decay;
            continue;
        }

        float sky_mask = 1.0;
        if (u_has_depth > 0.5) {
            float raw_depth = texture(u_scene_depth, uv).r;
            sky_mask = smoothstep(0.992, 0.999, raw_depth);
        }

        vec3 scene_sample = texture(u_scene_color, uv).rgb;
        float lum = dot(scene_sample, vec3(0.2126, 0.7152, 0.0722));
        float bright = max(lum - 0.35, 0.0);

        accum += (scene_sample * 0.35 + u_sun_color * bright * 0.65) * sky_mask * illumination_decay;
        illumination_decay *= u_decay;
    }

    vec3 out_rays = accum * (u_strength * u_sun_visibility / float(kSamples));
    fragColor = vec4(max(out_rays, vec3(0.0)), 1.0);
}
