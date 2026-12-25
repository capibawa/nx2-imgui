#version 460

layout (location = 0) flat in vec4 sideColor;
layout (location = 0) out vec4 outColor;

void main() { outColor = sideColor; }
