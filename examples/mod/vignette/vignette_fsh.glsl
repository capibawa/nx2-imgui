#version 460

layout (location = 0) in vec2 position;

// the same as in main.cpp
layout (std140, binding = 0) uniform Settings
{
    float strength;
    float start; // from the middle, 1 is the edge
} settings;

layout (location = 0) out vec4 target;

// ordered dithering, as there are only a few steps between dark colors
const float dither[64] = float[](
     0, 32,  8, 40,  2, 34, 10, 42,
    48, 16, 56, 24, 50, 18, 58, 26,
    12, 44,  4, 36, 14, 46,  6, 38,
    60, 28, 52, 20, 62, 30, 54, 22,
     3, 35, 11, 43,  1, 33,  9, 41,
    51, 19, 59, 27, 49, 17, 57, 25,
    15, 47,  7, 39, 13, 45,  5, 37,
    63, 31, 55, 23, 61, 29, 53, 21);

void main()
{
    float dark = settings.strength * smoothstep(settings.start, 1.5, length(position));
    if (dark == 0.0)
        discard;
    ivec2 pixel = ivec2(gl_FragCoord.xy) & 7;
    dark += (dither[pixel.y * 8 + pixel.x] - 31.5) / 64.0 / 255.0;
    target = vec4(0.0, 0.0, 0.0, clamp(dark, 0.0, 1.0));
}
