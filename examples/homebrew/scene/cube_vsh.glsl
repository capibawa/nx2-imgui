#version 460

layout (std140, binding = 0) uniform Cube
{
    vec4  color;
    vec2  turn; // around x and y
    float size, aspect;
};

layout (location = 0) flat out vec4 sideColor;

// a side is two triangles, counterclockwise from the outside. sides that face away are clockwise on screen, and aren't drawn
const vec2 corners[6] = { vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(-1, -1), vec2(1, 1), vec2(-1, 1) };

// from the front to another side of the cube
vec3 toSide(vec3 pos, int side)
{
    if (side >= 3)
        pos.xz = -pos.xz;
    return side % 3 == 0 ? pos : side % 3 == 1 ? pos.yzx : pos.zxy;
}

mat2 rotation(float angle) { return mat2(cos(angle), sin(angle), -sin(angle), cos(angle)); }

vec3 turned(vec3 pos)
{
    pos.xz = rotation(turn.y) * pos.xz;
    pos.yz = rotation(turn.x) * pos.yz;
    return pos;
}

void main()
{
    int side = gl_VertexID / 6;
    vec3 normal = turned(toSide(vec3(0, 0, 1), side));
    vec3 pos = turned(toSide(vec3(corners[gl_VertexID % 6], 1), side)) * size;
    // there is no depth buffer, so z only has to be in view
    gl_Position = vec4(pos.x * 2 / aspect, pos.y * 2, 0, 5 - pos.z);
    float light = 0.3 + 0.7 * max(dot(normal, normalize(vec3(-1, 2, 3))), 0);
    sideColor = vec4(color.rgb * light, 1);
}
