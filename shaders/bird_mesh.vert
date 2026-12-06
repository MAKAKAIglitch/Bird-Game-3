#version 450

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inTexcoord;
layout(location = 3) in vec4 inBaseColor;
layout(location = 4) in vec2 inMetallicRoughness;
layout(location = 5) in vec2 inMaterialOptions;
layout(location = 6) in uvec4 inJoints;
layout(location = 7) in vec4 inWeights;

layout(set = 1, binding = 0, std430) readonly buffer SkinPalette
{
    mat4 jointMatrices[];
} skinPalette;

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
    vec4 localPosition = vec4(inPosition, 1.0);
    vec3 localNormal = inNormal;

    // Static vertices carry zero weights and bypass the skin palette entirely.
    vec4 weights = max(inWeights, vec4(0.0));
    float totalWeight = dot(weights, vec4(1.0));
    if (totalWeight > 0.00001)
    {
        weights /= totalWeight;
        mat4 skinMatrix = mat4(0.0);
        skinMatrix += skinPalette.jointMatrices[inJoints.x] * weights.x;
        skinMatrix += skinPalette.jointMatrices[inJoints.y] * weights.y;
        skinMatrix += skinPalette.jointMatrices[inJoints.z] * weights.z;
        skinMatrix += skinPalette.jointMatrices[inJoints.w] * weights.w;

        localPosition = skinMatrix * localPosition;
        localNormal = mat3(skinMatrix) * localNormal;
    }

    gl_Position = scene.viewProjection * scene.model * localPosition;
    fragmentNormal = normalize(mat3(scene.model) * localNormal);
    fragmentTexcoord = inTexcoord;
    fragmentBaseColor = inBaseColor;
    fragmentMetallicRoughness = inMetallicRoughness;
    fragmentMaterialOptions = inMaterialOptions;
}
