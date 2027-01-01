#version 300 es
precision highp float;

uniform sampler2D u_tex;
uniform vec2 u_texel_size;
uniform float u_threshold;
uniform float u_is_first_pass;

in vec2 v_uv;
out vec4 fragColor;

vec3 SanitizeColor(vec3 c) {
    bvec3 bad = bvec3(isnan(c.x) || isinf(c.x),
                      isnan(c.y) || isinf(c.y),
                      isnan(c.z) || isinf(c.z));
    c = mix(c, vec3(0.0), bad);
    return clamp(c, vec3(0.0), vec3(16.0));
}

vec3 SoftThreshold(vec3 col, float thresh) {
    float lum = dot(col, vec3(0.2126, 0.7152, 0.0722));
    // Wide smooth knee eliminates sharp circular edges around streetlamps and coronas.
    float knee = max(thresh * 0.85, 0.12);
    float soft = lum - thresh + knee;
    soft = clamp(soft, 0.0, 2.0 * knee);
    soft = (soft * soft) / (4.0 * knee + 1e-5);
    float contrib = max(soft, lum - thresh) / max(lum, 1e-5);
    return col * max(contrib, 0.0);
}

float KarisWeight(vec3 col) {
    float lum = dot(col, vec3(0.2126, 0.7152, 0.0722));
    return 1.0 / (1.0 + lum);
}

void main() {
    vec2 half_px = u_texel_size;
    vec3 c0 = SanitizeColor(texture(u_tex, v_uv).rgb);
    vec3 c1 = SanitizeColor(texture(u_tex, v_uv + vec2(-half_px.x, -half_px.y)).rgb);
    vec3 c2 = SanitizeColor(texture(u_tex, v_uv + vec2( half_px.x, -half_px.y)).rgb);
    vec3 c3 = SanitizeColor(texture(u_tex, v_uv + vec2(-half_px.x,  half_px.y)).rgb);
    vec3 c4 = SanitizeColor(texture(u_tex, v_uv + vec2( half_px.x,  half_px.y)).rgb);

    if (u_is_first_pass > 0.5) {
        c0 = SoftThreshold(c0, u_threshold);
        c1 = SoftThreshold(c1, u_threshold);
        c2 = SoftThreshold(c2, u_threshold);
        c3 = SoftThreshold(c3, u_threshold);
        c4 = SoftThreshold(c4, u_threshold);

        float w0 = 0.5 * KarisWeight(c0);
        float w1 = 0.125 * KarisWeight(c1);
        float w2 = 0.125 * KarisWeight(c2);
        float w3 = 0.125 * KarisWeight(c3);
        float w4 = 0.125 * KarisWeight(c4);
        float w_sum = max(w0 + w1 + w2 + w3 + w4, 1e-5);
        vec3 res = (c0 * w0 + c1 * w1 + c2 * w2 + c3 * w3 + c4 * w4) / w_sum;
        fragColor = vec4(res, 1.0);
    } else {
        vec3 res = c0 * 0.5 + (c1 + c2 + c3 + c4) * 0.125;
        fragColor = vec4(res, 1.0);
    }
}
