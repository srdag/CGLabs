#version 450

layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
#if LAB >= 3
layout(location = 2) in vec2 uv;
#endif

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

layout(location = 0) out vec3 worldNormal;
#if LAB >= 2
layout(location = 1) out vec3 worldPosition;
#endif
#if LAB >= 3
layout(location = 2) out vec2 textureUv;
#endif

void main() {
    vec4 world = model.transform * vec4(position, 1.0);
    gl_Position = scene.viewProjection * world;
    worldNormal = mat3(model.normalTransform) * normal;
#if LAB >= 2
    worldPosition = world.xyz;
#endif
#if LAB >= 3
    textureUv = uv;
#endif
}
