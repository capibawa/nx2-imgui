#version 460

layout (location = 0) in vec2 fragTexCoord;
layout (location = 1) in vec4 fragTint;

layout (binding = 0) uniform sampler2D image;

// from the texture's colors to those of the game's picture, as Encode does it in imgui_impl_nvn.cpp
layout (std140, binding = 0) uniform Encoding
{
    float curve; // 1 from srgb's to linear light, -1 for the other way, or 0
    float scale;
    float isPq;
} encoding;

layout (location = 0) out vec4 target;

void main()
{
    vec4 color = texture(image, fragTexCoord) * fragTint;
    color.rgb = max(color.rgb, 0.0);
    if (encoding.curve > 0.0)
        color.rgb = mix(color.rgb / 12.92, pow((color.rgb + 0.055) / 1.055, vec3(2.4)), greaterThan(color.rgb, vec3(0.04045)));
    else if (encoding.curve < 0.0)
        color.rgb = mix(color.rgb * 12.92, 1.055 * pow(color.rgb, vec3(1.0 / 2.4)) - 0.055, greaterThan(color.rgb, vec3(0.0031308)));
    color.rgb *= encoding.scale;
    if (encoding.isPq != 0.0)
    {
        // srgb's primaries in those of hdr10
        const mat3 toHdr10 = mat3(0.6274, 0.0691, 0.0164, 0.3293, 0.9195, 0.0880, 0.0433, 0.0114, 0.8956);
        vec3 y = pow(toHdr10 * color.rgb, vec3(0.1593017578125));
        color.rgb = pow((0.8359375 + 18.8515625 * y) / (1.0 + 18.6875 * y), vec3(78.84375));
    }
    target = color;
}
