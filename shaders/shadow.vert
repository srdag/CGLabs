#version 450

layout(location = 0) in vec3 position;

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

void main() {
    gl_Position = scene.lightViewProjection * model.transform * vec4(position, 1.0);
}
