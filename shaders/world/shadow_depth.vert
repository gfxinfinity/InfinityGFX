#version 300 es
precision highp float;

// Minimal depth-only directional shadow vertex shader for M4.
// Expects object/world position in attribute location 0.
layout(location = 0) in vec3 a_position;

uniform mat4 u_shadowVP;
uniform mat4 u_model;

void main() {
    gl_Position = u_shadowVP * (u_model * vec4(a_position, 1.0));
}
