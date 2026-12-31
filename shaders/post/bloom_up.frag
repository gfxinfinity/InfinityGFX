#version 300 es
precision highp float;

uniform sampler2D u_tex;
uniform vec2 u_texel_size;
uniform float u_scatter;

in vec2 v_uv;
out vec4 fragColor;

void main() {
    vec2 hp = u_texel_size * 0.5;

    vec3 sum = vec3(0.0);
    sum += texture(u_tex, v_uv + vec2(-hp.x * 2.0,  0.0)).rgb;
    sum += texture(u_tex, v_uv + vec2(-hp.x,        hp.y)).rgb * 2.0;
    sum += texture(u_tex, v_uv + vec2( 0.0,         hp.y * 2.0)).rgb;
    sum += texture(u_tex, v_uv + vec2( hp.x,        hp.y)).rgb * 2.0;
    sum += texture(u_tex, v_uv + vec2( hp.x * 2.0,  0.0)).rgb;
    sum += texture(u_tex, v_uv + vec2( hp.x,       -hp.y)).rgb * 2.0;
    sum += texture(u_tex, v_uv + vec2( 0.0,        -hp.y * 2.0)).rgb;
    sum += texture(u_tex, v_uv + vec2(-hp.x,       -hp.y)).rgb * 2.0;

    vec3 res = (sum * (1.0 / 12.0)) * u_scatter;
    fragColor = vec4(max(res, vec3(0.0)), 1.0);
}
