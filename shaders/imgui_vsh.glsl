#version 460

// ImDrawVert
layout (location = 0) in vec2 position;
layout (location = 1) in vec2 texCoord;
layout (location = 2) in vec4 tint;

layout (std140, binding = 0) uniform Projection
{
    vec2 scale;
    vec2 offset;
} projection;

layout (location = 0) out vec2 fragTexCoord;
layout (location = 1) out vec4 fragTint;

void main()
{
    gl_Position = vec4(position * projection.scale + projection.offset, 0.0, 1.0);
    fragTint = tint;
    fragTexCoord = texCoord;
}
