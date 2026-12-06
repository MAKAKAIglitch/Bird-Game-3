#version 450

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inTexcoord;
layout(location = 3) in vec4 inBaseColor;
layout(location = 4) in vec2 inMetallicRoughness;
layout(location = 5) in vec2 inMaterialOptions;

layout(location = 0) out vec3 fragmentNormal;
layout(location = 1) out vec2 fragmentTexcoord;
layout(location = 2) out vec4 fragmentBaseColor;
layout(location = 3) out vec2 fragmentMetallicRoughness;
layout(location = 4) out vec2 fragmentMaterialOptions;

layout(push_constant) uniform ScenePushConstants
{
    mat4 viewProjection;
    mat4 model;
} scene;

void main()
{
    gl_Position = scene.viewProjection * scene.model * vec4(inPosition, 1.0);
    fragmentNormal = normalize(mat3(scene.model) * inNormal);
    fragmentTexcoord = inTexcoord;
    fragmentBaseColor = inBaseColor;
    fragmentMetallicRoughness = inMetallicRoughness;
    fragmentMaterialOptions = inMaterialOptions;
}
