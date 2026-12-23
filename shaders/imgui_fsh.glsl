#version 460

layout (location = 0) in vec2 fragTexCoord;
layout (location = 1) in vec4 fragTint;

layout (binding = 0) uniform sampler2D image;

layout (location = 0) out vec4 target;

void main()
{
    vec4 texel = texture(image, fragTexCoord);
    target = texel * fragTint;
}
