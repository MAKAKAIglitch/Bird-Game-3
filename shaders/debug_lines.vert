#version 450

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inColor;

layout(location = 0) out vec3 fragmentColor;

layout(push_constant) uniform ScenePushConstants
{
    mat4 viewProjection;
    mat4 model;
} scene;

void main()
{
    gl_Position = scene.viewProjection * scene.model * vec4(inPosition, 1.0);
    fragmentColor = inColor;
}
