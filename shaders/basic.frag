#version 450

layout(set = 0, binding = 0, std140) uniform Scene {
    mat4 viewProjection;
    mat4 lightViewProjection;
    vec4 cameraPosition;
    vec4 lightDirection;
    vec4 lightColor;
    vec4 ambient;
} scene;

layout(set = 0, binding = 1, std140) uniform Model {
    mat4 transform;
    mat4 normalTransform;
    vec4 albedo;
    vec4 specular;
} model;

layout(location = 0) in vec3 worldNormal;
#if LAB >= 2
layout(location = 1) in vec3 worldPosition;
#endif
#if LAB >= 3
layout(location = 2) in vec2 textureUv;
layout(set = 0, binding = 2) uniform sampler2D albedoTexture;
#endif
#if LAB >= 4
layout(set = 0, binding = 3) uniform sampler2DShadow shadowMap;
#endif

layout(location = 0) out vec4 outColor;

#if LAB >= 4
float sunlight() {
    vec4 lightPosition = scene.lightViewProjection * vec4(worldPosition, 1.0);
    vec3 coordinates = lightPosition.xyz / lightPosition.w;
    coordinates.xy = coordinates.xy * 0.5 + 0.5;

    if (any(lessThan(coordinates, vec3(0.0))) ||
        any(greaterThanEqual(coordinates, vec3(1.0)))) {
        return 1.0;
    }

    return texture(shadowMap, coordinates);
}
#endif

void main() {
    vec3 normal = normalize(worldNormal);
#if LAB >= 3
    vec3 albedo = texture(albedoTexture, textureUv).rgb;
#else
    vec3 albedo = model.albedo.rgb;
#endif

#if LAB == 1
    vec3 direction = normalize(vec3(0.5, 0.8, 1.0));
    float brightness = 0.45 + 0.55 * max(dot(normal, direction), 0.0);
    outColor = vec4(albedo * brightness, 1.0);
#else
    vec3 light = normalize(-scene.lightDirection.xyz);
    vec3 view = normalize(scene.cameraPosition.xyz - worldPosition);
    vec3 halfVector = light + view;
    float diffuse = max(dot(normal, light), 0.0);
    float highlight = 0.0;
    if (diffuse > 0.0 && dot(halfVector, halfVector) > 0.0) {
        vec3 halfDirection = normalize(halfVector);
        highlight = pow(max(dot(normal, halfDirection), 0.0), model.specular.w);
    }

    vec3 ambient = albedo * scene.ambient.rgb * scene.ambient.w;
    vec3 direct = (albedo * diffuse + model.specular.rgb * highlight)
        * scene.lightColor.rgb * scene.lightColor.w;
#if LAB >= 4
    direct *= sunlight();
#endif
    outColor = vec4(ambient + direct, 1.0);
#endif
}
