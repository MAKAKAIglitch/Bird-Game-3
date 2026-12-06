#version 450

layout(set = 0, binding = 0) uniform sampler2D baseColorTexture;
layout(set = 0, binding = 1) uniform sampler2D metallicRoughnessTexture;

layout(location = 0) in vec3 fragmentNormal;
layout(location = 1) in vec2 fragmentTexcoord;
layout(location = 2) in vec4 fragmentBaseColor;
layout(location = 3) in vec2 fragmentMetallicRoughness;
layout(location = 4) in vec2 fragmentMaterialOptions;
layout(location = 0) out vec4 outColor;

void main()
{
    vec4 baseColor = texture(baseColorTexture, fragmentTexcoord) *
                     fragmentBaseColor;
    if (fragmentMaterialOptions.x > 0.5 &&
        baseColor.a < fragmentMaterialOptions.y)
    {
        discard;
    }

    vec3 normal = normalize(fragmentNormal);
    vec3 lightDirection = normalize(vec3(-0.45, -0.35, 0.82));
    vec3 viewDirection = normalize(vec3(0.0, -0.35, 0.94));
    vec3 halfDirection = normalize(lightDirection + viewDirection);

    vec4 metallicRoughnessSample =
        texture(metallicRoughnessTexture, fragmentTexcoord);
    float metallic = clamp(
        fragmentMetallicRoughness.x * metallicRoughnessSample.b, 0.0, 1.0);
    float roughness = clamp(
        fragmentMetallicRoughness.y * metallicRoughnessSample.g, 0.04, 1.0);

    float nDotL = max(dot(normal, lightDirection), 0.0);
    float nDotV = max(dot(normal, viewDirection), 0.0);
    float nDotH = max(dot(normal, halfDirection), 0.0);
    float roughnessPower = mix(128.0, 4.0, roughness);
    float specularLobe = pow(nDotH, roughnessPower);
    vec3 base = baseColor.rgb;
    vec3 f0 = mix(vec3(0.04), base, metallic);
    vec3 diffuse = base * (1.0 - metallic) * nDotL;
    vec3 specular = f0 * specularLobe * nDotL;

    vec3 ambient = base * (0.18 * (1.0 - metallic));
    vec3 color = ambient + diffuse * 0.78 + specular * 0.35;
    outColor = vec4(color, baseColor.a);
}
