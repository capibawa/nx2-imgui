#version 460

layout (location = 0) out vec2 position; // -1 to 1

// one triangle, twice as large as the picture. an array of corners would need scratch memory
void main()
{
    position = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 4.0 - 1.0;
    gl_Position = vec4(position, 0.0, 1.0);
}
