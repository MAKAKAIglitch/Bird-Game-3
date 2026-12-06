#version 450

layout(location = 0) in vec3 fragmentNormal;
layout(location = 1) in vec2 fragmentTexcoord;
layout(location = 0) out vec4 outColor;

void main()
{
    const vec3 plumageBase = vec3(0.48, 0.43, 0.36);
    const vec3 lightDirection = normalize(vec3(-0.45, -0.35, 0.82));
    const vec3 normal = normalize(fragmentNormal);

    const float diffuse = max(dot(normal, lightDirection), 0.0);
    const float shade = 0.28 + 0.72 * diffuse;
    const float featherTint = 0.96 + 0.04 * fract(
        (fragmentTexcoord.x + fragmentTexcoord.y) * 8.0);

    outColor = vec4(plumageBase * shade * featherTint, 1.0);
}
