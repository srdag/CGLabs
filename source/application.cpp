#include "application.hpp"
#include "graphics.hpp"
#include "texture_reader.hpp"

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <imgui.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using graphics::Buffer;
using graphics::Image;
using graphics::check;
using graphics::internal::context;

constexpr int lab = LAB;
constexpr uint32_t shadowSize = 1024;
constexpr int modelCount = lab == 4 ? 2 : 1;
constexpr VkDescriptorType modelDescriptor = lab >= 3
    ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;

struct Vertex {
    glm::vec3 position;
    glm::vec3 normal;
    glm::vec2 uv;
};

struct SceneData {
    glm::mat4 viewProjection;
    glm::mat4 lightViewProjection;
    glm::vec4 cameraPosition;
    glm::vec4 lightDirection;
    glm::vec4 lightColor;
    glm::vec4 ambient;
};

struct ModelData {
    glm::mat4 transform;
    glm::mat4 normalTransform;
    glm::vec4 albedo;
    glm::vec4 specular;
};

static_assert(sizeof(SceneData) == 192);
static_assert(sizeof(ModelData) == 160);

struct Mesh {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;

    void addTriangle(glm::vec3 a, glm::vec3 b, glm::vec3 c) {
        glm::vec3 normal = glm::normalize(glm::cross(b - a, c - a));
        uint32_t first = static_cast<uint32_t>(vertices.size());
        vertices.insert(vertices.end(), {
            {a, normal, {0.5f, 0.0f}},
            {b, normal, {0.0f, 1.0f}},
            {c, normal, {1.0f, 1.0f}}
        });
        indices.insert(indices.end(), {first, first + 1, first + 2});
    }

    void addOctahedron() {
        constexpr float radius = 1.3f;
        const glm::vec3 top(0, radius, 0);
        const glm::vec3 bottom(0, -radius, 0);
        const glm::vec3 equator[] = {
            {radius, 0, 0}, {0, 0, radius}, {-radius, 0, 0}, {0, 0, -radius}
        };
        for (int i = 0; i < 4; ++i) {
            glm::vec3 current = equator[i];
            glm::vec3 next = equator[(i + 1) % 4];
            addTriangle(top, next, current);
            addTriangle(bottom, current, next);
        }
    }

    void addFloor() {
        uint32_t first = static_cast<uint32_t>(vertices.size());
        constexpr float y = -1.4f;
        constexpr glm::vec3 up(0, 1, 0);
        vertices.insert(vertices.end(), {
            {{-5, y, -5}, up, {0, 0}}, {{-5, y, 5}, up, {0, 8}},
            {{5, y, 5}, up, {8, 8}}, {{5, y, -5}, up, {8, 0}}
        });
        indices.insert(indices.end(), {first, first + 1, first + 2, first, first + 2, first + 3});
    }
};

struct Settings {
    bool orthographic = false;
    glm::vec3 position{0, lab == 4 ? -0.07f : 0.0f, 0};
    glm::vec3 rotation{0, 15, 0};
    glm::vec3 scale{1, 1, 1};
    glm::vec3 camera{3.4f, 2.4f, 5.3f};
    float yaw = -32.7f;
    float pitch = -20.9f;
    float fieldOfView = 50;
    float lightYaw = -40;
    float lightPitch = 48;
    glm::vec3 lightColor{1, 0.96f, 0.89f};
    float lightPower = 0.9f;
    glm::vec3 ambientColor{1, 1, 1};
    float ambientPower = 0.32f;
    glm::vec3 albedo{0.25f, 0.69f, 0.8f};
    glm::vec3 specular{0.8f, 0.8f, 0.8f};
    float shininess = 36;
    float shadowRadius = 5;
    float depthBias = 2;
};

glm::vec3 direction(float yaw, float pitch) {
    yaw = glm::radians(yaw);
    pitch = glm::radians(pitch);
    return {
        std::sin(yaw) * std::cos(pitch),
        std::sin(pitch),
        -std::cos(yaw) * std::cos(pitch)
    };
}

void drawControls(Settings& settings) {
    ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(350, 0), ImGuiCond_FirstUseEver);
    ImGui::Begin("Octahedron");
    ImGui::PushItemWidth(192);
    if (ImGui::CollapsingHeader("Object", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::SliderFloat3("Position", glm::value_ptr(settings.position), -3, 3);
        ImGui::SliderFloat3("Rotation", glm::value_ptr(settings.rotation), -180, 180);
        ImGui::SliderFloat3("Scale", glm::value_ptr(settings.scale), 0.15f, 3);
    }
    if (ImGui::CollapsingHeader("Camera", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Checkbox("Orthographic", &settings.orthographic);
        if constexpr (lab >= 2) {
            ImGui::SliderFloat3("Eye position", glm::value_ptr(settings.camera), -12, 12);
            ImGui::SliderFloat("Yaw", &settings.yaw, -180, 180);
            ImGui::SliderFloat("Pitch", &settings.pitch, -89, 89);
            ImGui::SliderFloat("Field of view", &settings.fieldOfView, 20, 100);
        }
    }
    if constexpr (lab >= 2) {
        if (ImGui::CollapsingHeader("Sun and ambient", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::SliderFloat("Sun yaw", &settings.lightYaw, -180, 180);
            ImGui::SliderFloat("Sun elevation", &settings.lightPitch, -89, 89);
            ImGui::ColorEdit3("Sun color", glm::value_ptr(settings.lightColor));
            ImGui::SliderFloat("Sun intensity", &settings.lightPower, 0, 3);
            ImGui::ColorEdit3("Ambient color", glm::value_ptr(settings.ambientColor));
            ImGui::SliderFloat("Ambient intensity", &settings.ambientPower, 0, 1);
        }
        if (ImGui::CollapsingHeader("Material")) {
            if constexpr (lab == 2) {
                ImGui::ColorEdit3("Albedo", glm::value_ptr(settings.albedo));
            }
            ImGui::ColorEdit3("Specular color", glm::value_ptr(settings.specular));
            ImGui::SliderFloat("Shininess", &settings.shininess, 1, 128);
        }
    }
    if constexpr (lab == 4) {
        if (ImGui::CollapsingHeader("Shadow", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::SliderFloat("Coverage radius", &settings.shadowRadius, 1, 12);
            ImGui::SliderFloat("Depth bias", &settings.depthBias, 0, 12);
        }
    }
    if (ImGui::Button("Reset")) {
        settings = Settings{};
    }
    ImGui::PopItemWidth();
    ImGui::End();
}

void imageBarrier(VkCommandBuffer command, VkImage image, VkImageAspectFlags aspect,
                  VkImageLayout oldLayout, VkImageLayout newLayout,
                  VkPipelineStageFlags2 sourceStage, VkAccessFlags2 sourceAccess,
                  VkPipelineStageFlags2 targetStage, VkAccessFlags2 targetAccess) {
    VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    barrier.srcStageMask = sourceStage;
    barrier.srcAccessMask = sourceAccess;
    barrier.dstStageMask = targetStage;
    barrier.dstAccessMask = targetAccess;
    barrier.oldLayout = oldLayout;
    barrier.newLayout = newLayout;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange = {aspect, 0, 1, 0, 1};
    VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(command, &dependency);
}

void setViewport(VkCommandBuffer command, VkExtent2D extent) {
    VkViewport viewport{0, 0, static_cast<float>(extent.width),
                        static_cast<float>(extent.height), 0, 1};
    VkRect2D scissor{{0, 0}, extent};
    vkCmdSetViewport(command, 0, 1, &viewport);
    vkCmdSetScissor(command, 0, 1, &scissor);
}

class Scene {
public:
    explicit Scene(const std::filesystem::path& assetDirectory);
    ~Scene();

    void update(const Settings& settings);
    void drawShadow(VkCommandBuffer command, float bias);
    void draw(VkCommandBuffer command);

private:
    Scene() = default;

    Buffer vertexBuffer{};
    Buffer indexBuffer{};
    Buffer sceneBuffer{};
    Buffer modelBuffer{};
    VkDeviceSize modelStride = sizeof(ModelData);
    uint32_t octahedronIndexCount = 0;
    VkDescriptorSetLayout descriptorLayout{};
    VkDescriptorPool descriptorPool{};
    VkDescriptorSet descriptorSet{};
    VkPipelineLayout pipelineLayout{};
    VkPipeline mainPipeline{};
    VkPipeline shadowPipeline{};
    Image texture{};
    Image shadowMap{};
    VkSampler textureSampler{};
    VkSampler shadowSampler{};
    VkFormat shadowFormat = VK_FORMAT_UNDEFINED;
    bool shadowReady = false;

    Buffer uploadMesh(const void* data, VkDeviceSize size, VkBufferUsageFlags usage);
    void createTexture(const std::filesystem::path& path);
    void createShadowMap();
    void createDescriptors();
    VkPipeline createPipeline(const std::filesystem::path& directory, bool shadow);
    void drawMeshes(VkCommandBuffer command, VkPipeline pipeline);
};

Scene::Scene(const std::filesystem::path& assetDirectory)
    : Scene() {
    Mesh mesh;
    mesh.addOctahedron();
    octahedronIndexCount = static_cast<uint32_t>(mesh.indices.size());
    if constexpr (lab == 4) {
        mesh.addFloor();
    }
    vertexBuffer = uploadMesh(mesh.vertices.data(), mesh.vertices.size() * sizeof(Vertex),
                              VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    indexBuffer = uploadMesh(mesh.indices.data(), mesh.indices.size() * sizeof(uint32_t),
                             VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
    if constexpr (lab >= 3) {
        createTexture(assetDirectory / "texture.png");
    }
    if constexpr (lab == 4) {
        createShadowMap();
    }
    createDescriptors();
    mainPipeline = createPipeline(assetDirectory, false);
    if constexpr (lab == 4) {
        shadowPipeline = createPipeline(assetDirectory, true);
    }
}

Scene::~Scene() {
    vkDeviceWaitIdle(context.device);
    vkDestroyPipeline(context.device, shadowPipeline, nullptr);
    vkDestroyPipeline(context.device, mainPipeline, nullptr);
    vkDestroyPipelineLayout(context.device, pipelineLayout, nullptr);
    vkDestroyDescriptorPool(context.device, descriptorPool, nullptr);
    vkDestroyDescriptorSetLayout(context.device, descriptorLayout, nullptr);
    vkDestroySampler(context.device, shadowSampler, nullptr);
    vkDestroySampler(context.device, textureSampler, nullptr);
    graphics::destroyImage(shadowMap);
    graphics::destroyImage(texture);
    graphics::destroyBuffer(modelBuffer);
    graphics::destroyBuffer(sceneBuffer);
    graphics::destroyBuffer(indexBuffer);
    graphics::destroyBuffer(vertexBuffer);
}

Buffer Scene::uploadMesh(const void* data, VkDeviceSize size, VkBufferUsageFlags usage) {
    if constexpr (lab >= 3) {
        return graphics::createDeviceBuffer(size, usage, data);
    }
    return graphics::createBuffer(size, usage, data);
}

void Scene::createTexture(const std::filesystem::path& path) {
    TexturePixels pixels = loadTexturePixels(path);
    uint32_t width = static_cast<uint32_t>(pixels.width);
    uint32_t height = static_cast<uint32_t>(pixels.height);
    texture = graphics::createImage(width, height, VK_FORMAT_R8G8B8A8_SRGB,
                                   VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                   VK_IMAGE_ASPECT_COLOR_BIT);

    Buffer staging = graphics::createBuffer(pixels.rgba.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, pixels.rgba.data());
    try {
        graphics::runUpload([&](VkCommandBuffer command) {
            imageBarrier(command, texture.image, VK_IMAGE_ASPECT_COLOR_BIT,
                         VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                         VK_PIPELINE_STAGE_2_NONE, 0, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
            VkBufferImageCopy copy{};
            copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            copy.imageExtent = {width, height, 1};
            vkCmdCopyBufferToImage(command, staging.buffer, texture.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
            imageBarrier(command, texture.image, VK_IMAGE_ASPECT_COLOR_BIT,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                         VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                         VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        });
    } catch (...) {
        graphics::destroyBuffer(staging);
        throw;
    }
    graphics::destroyBuffer(staging);

    VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sampler.magFilter = VK_FILTER_LINEAR;
    sampler.minFilter = VK_FILTER_LINEAR;
    sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sampler.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sampler.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    check(vkCreateSampler(context.device, &sampler, nullptr, &textureSampler), "create texture sampler");
}

void Scene::createShadowMap() {
    for (VkFormat candidate : {VK_FORMAT_D32_SFLOAT, VK_FORMAT_D16_UNORM}) {
        VkFormatProperties3 features{VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_3};
        VkFormatProperties2 properties{VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_2, &features};
        vkGetPhysicalDeviceFormatProperties2(context.physical_device, candidate, &properties);
        constexpr VkFormatFeatureFlags2 needed = VK_FORMAT_FEATURE_2_DEPTH_STENCIL_ATTACHMENT_BIT
                                              | VK_FORMAT_FEATURE_2_SAMPLED_IMAGE_BIT
                                              | VK_FORMAT_FEATURE_2_SAMPLED_IMAGE_DEPTH_COMPARISON_BIT;
        if ((features.optimalTilingFeatures & needed) == needed) {
            shadowFormat = candidate;
            break;
        }
    }
    if (shadowFormat == VK_FORMAT_UNDEFINED) {
        throw std::runtime_error("No supported shadow map format");
    }
    shadowMap = graphics::createImage(shadowSize, shadowSize, shadowFormat,
                                     VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                     VK_IMAGE_ASPECT_DEPTH_BIT);

    VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sampler.magFilter = VK_FILTER_NEAREST;
    sampler.minFilter = VK_FILTER_NEAREST;
    sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sampler.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    sampler.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    sampler.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
    sampler.compareEnable = VK_TRUE;
    sampler.compareOp = VK_COMPARE_OP_LESS;
    check(vkCreateSampler(context.device, &sampler, nullptr, &shadowSampler), "create shadow sampler");
}

void Scene::createDescriptors() {
    VkPhysicalDeviceProperties properties;
    vkGetPhysicalDeviceProperties(context.physical_device, &properties);
    VkDeviceSize alignment = properties.limits.minUniformBufferOffsetAlignment;
    modelStride = (sizeof(ModelData) + alignment - 1) / alignment * alignment;

    sceneBuffer = graphics::createBuffer(sizeof(SceneData), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
    modelBuffer = graphics::createBuffer(modelStride * modelCount, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);

    constexpr VkShaderStageFlags stages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    const VkDescriptorSetLayoutBinding bindings[] = {
        {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, stages, nullptr},
        {1, modelDescriptor, 1, stages, nullptr},
        {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}
    };
    const uint32_t bindingCount = lab < 3 ? 2 : lab;
    VkDescriptorSetLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    layoutInfo.bindingCount = bindingCount;
    layoutInfo.pBindings = bindings;
    check(vkCreateDescriptorSetLayout(context.device, &layoutInfo, nullptr, &descriptorLayout),
          "create descriptor layout");

    const VkDescriptorPoolSize poolSizes[] = {
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, lab < 3 ? 2u : 1u},
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1},
        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, bindingCount - 2}
    };
    VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    poolInfo.maxSets = 1;
    poolInfo.poolSizeCount = lab < 3 ? 1 : 3;
    poolInfo.pPoolSizes = poolSizes;
    check(vkCreateDescriptorPool(context.device, &poolInfo, nullptr, &descriptorPool), "create descriptor pool");

    VkDescriptorSetAllocateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    setInfo.descriptorPool = descriptorPool;
    setInfo.descriptorSetCount = 1;
    setInfo.pSetLayouts = &descriptorLayout;
    check(vkAllocateDescriptorSets(context.device, &setInfo, &descriptorSet), "allocate descriptor set");

    const VkDescriptorBufferInfo sceneInfo{sceneBuffer.buffer, 0, sizeof(SceneData)};
    const VkDescriptorBufferInfo modelInfo{modelBuffer.buffer, 0, sizeof(ModelData)};
    const VkDescriptorImageInfo textureInfo{textureSampler, texture.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkDescriptorImageInfo shadowInfo{shadowSampler, shadowMap.view, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
    const VkWriteDescriptorSet writes[] = {
        {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, descriptorSet, 0, 0, 1,
         VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &sceneInfo, nullptr},
        {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, descriptorSet, 1, 0, 1,
         modelDescriptor, nullptr, &modelInfo, nullptr},
        {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, descriptorSet, 2, 0, 1,
         VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &textureInfo, nullptr, nullptr},
        {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, descriptorSet, 3, 0, 1,
         VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &shadowInfo, nullptr, nullptr}
    };
    vkUpdateDescriptorSets(context.device, bindingCount, writes, 0, nullptr);

    VkPipelineLayoutCreateInfo pipelineInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pipelineInfo.setLayoutCount = 1;
    pipelineInfo.pSetLayouts = &descriptorLayout;
    check(vkCreatePipelineLayout(context.device, &pipelineInfo, nullptr, &pipelineLayout),
          "create pipeline layout");
}

VkPipeline Scene::createPipeline(const std::filesystem::path& directory, bool shadow) {
    std::string prefix = "lab" + std::to_string(lab);
    VkShaderModule vertex = graphics::loadShaderModule(directory / (shadow ? "shadow.vert.spv" : prefix + ".vert.spv"));
    VkShaderModule fragment = VK_NULL_HANDLE;
    if (!shadow) {
        try {
            fragment = graphics::loadShaderModule(directory / (prefix + ".frag.spv"));
        } catch (...) {
            vkDestroyShaderModule(context.device, vertex, nullptr);
            throw;
        }
    }

    const VkPipelineShaderStageCreateInfo shaders[] = {
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vertex, "main", nullptr},
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fragment, "main", nullptr}
    };
    const VkVertexInputBindingDescription vertexBinding{0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
    const VkVertexInputAttributeDescription attributes[] = {
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT, static_cast<uint32_t>(offsetof(Vertex, position))},
        {1, 0, VK_FORMAT_R32G32B32_SFLOAT, static_cast<uint32_t>(offsetof(Vertex, normal))},
        {2, 0, VK_FORMAT_R32G32_SFLOAT, static_cast<uint32_t>(offsetof(Vertex, uv))}
    };
    VkPipelineVertexInputStateCreateInfo input{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    input.vertexBindingDescriptionCount = 1;
    input.pVertexBindingDescriptions = &vertexBinding;
    input.vertexAttributeDescriptionCount = shadow ? 1u : lab >= 3 ? 3u : 2u;
    input.pVertexAttributeDescriptions = attributes;

    VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    raster.lineWidth = 1;
    raster.depthBiasEnable = shadow;
    VkPipelineMultisampleStateCreateInfo samples{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo depth{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    depth.depthTestEnable = VK_TRUE;
    depth.depthWriteEnable = VK_TRUE;
    depth.depthCompareOp = VK_COMPARE_OP_LESS;

    VkPipelineColorBlendAttachmentState color{};
    color.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT
                         | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blend.attachmentCount = shadow ? 0u : 1u;
    blend.pAttachments = &color;
    const VkDynamicState states[] = {
        VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_DEPTH_BIAS
    };
    VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dynamic.dynamicStateCount = shadow ? 3u : 2u;
    dynamic.pDynamicStates = states;

    VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    rendering.depthAttachmentFormat = shadowFormat;
    VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    info.pNext = shadow ? &rendering : nullptr;
    info.stageCount = shadow ? 1u : 2u;
    info.pStages = shaders;
    info.pVertexInputState = &input;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &samples;
    info.pDepthStencilState = &depth;
    info.pColorBlendState = &blend;
    info.pDynamicState = &dynamic;
    info.layout = pipelineLayout;
    info.renderPass = shadow ? VK_NULL_HANDLE : context.render_pass;

    VkPipeline pipeline{};
    VkResult result = vkCreateGraphicsPipelines(context.device, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline);
    vkDestroyShaderModule(context.device, fragment, nullptr);
    vkDestroyShaderModule(context.device, vertex, nullptr);
    check(result, "create graphics pipeline");
    return pipeline;
}

void Scene::update(const Settings& settings) {
    constexpr glm::vec3 up(0, 1, 0);
    float aspect = static_cast<float>(context.swapchain_extent.width) / static_cast<float>(context.swapchain_extent.height);
    glm::mat4 projection;
    if (settings.orthographic) {
        projection = glm::ortho(-3 * aspect, 3 * aspect, -3.0f, 3.0f, 0.1f, 50.0f);
    } else {
        projection = glm::perspective(glm::radians(settings.fieldOfView), aspect, 0.1f, 50.0f);
    }
    projection[1][1] *= -1;
    glm::mat4 view = glm::lookAt(settings.camera,
                                settings.camera + direction(settings.yaw, settings.pitch), up);
    glm::vec3 toSun = direction(settings.lightYaw, settings.lightPitch);

    SceneData scene{};
    scene.viewProjection = projection * view;
    scene.cameraPosition = glm::vec4(settings.camera, 1);
    scene.lightDirection = glm::vec4(-toSun, 0);
    scene.lightColor = glm::vec4(settings.lightColor, settings.lightPower);
    scene.ambient = glm::vec4(settings.ambientColor, settings.ambientPower);

    if constexpr (lab == 4) {
        float radius = settings.shadowRadius;
        glm::mat4 lightProjection = glm::ortho(-radius, radius, -radius, radius, 0.1f, 40.0f);
        lightProjection[1][1] *= -1;
        glm::mat4 lightView = glm::lookAt(toSun * 16.0f, glm::vec3(0), up);
        scene.lightViewProjection = lightProjection * lightView;
    }
    std::memcpy(sceneBuffer.mapped, &scene, sizeof(scene));

    glm::vec3 angles = glm::radians(settings.rotation);
    glm::mat4 transform = glm::translate(glm::mat4(1), settings.position);
    transform = glm::rotate(transform, angles.x, glm::vec3(1, 0, 0));
    transform = glm::rotate(transform, angles.y, up);
    transform = glm::rotate(transform, angles.z, glm::vec3(0, 0, 1));
    transform = glm::scale(transform, settings.scale);
    const ModelData model{transform, glm::transpose(glm::inverse(transform)),
                          glm::vec4(settings.albedo, 1), glm::vec4(settings.specular, settings.shininess)};
    std::memcpy(modelBuffer.mapped, &model, sizeof(model));

    if constexpr (lab == 4) {
        const ModelData floor{glm::mat4(1), glm::mat4(1), glm::vec4(1), glm::vec4(0.08f, 0.08f, 0.08f, 32)};
        std::memcpy(static_cast<char*>(modelBuffer.mapped) + modelStride, &floor, sizeof(floor));
    }
}

void Scene::drawMeshes(VkCommandBuffer command, VkPipeline pipeline) {
    VkDeviceSize vertexOffset = 0;
    vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    vkCmdBindVertexBuffers(command, 0, 1, &vertexBuffer.buffer, &vertexOffset);
    vkCmdBindIndexBuffer(command, indexBuffer.buffer, 0, VK_INDEX_TYPE_UINT32);
    constexpr uint32_t offsetCount = lab >= 3 ? 1 : 0;
    uint32_t modelOffset = 0;
    vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 0, 1,
                            &descriptorSet, offsetCount, &modelOffset);
    vkCmdDrawIndexed(command, octahedronIndexCount, 1, 0, 0, 0);

    if constexpr (lab == 4) {
        modelOffset = static_cast<uint32_t>(modelStride);
        vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 0, 1,
                                &descriptorSet, 1, &modelOffset);
        vkCmdDrawIndexed(command, 6, 1, octahedronIndexCount, 0, 0);
    }
}

void Scene::drawShadow(VkCommandBuffer command, float bias) {
    constexpr VkPipelineStageFlags2 depthStages = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT
                                                | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    constexpr VkAccessFlags2 depthAccess = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT
                                         | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    imageBarrier(command, shadowMap.image, VK_IMAGE_ASPECT_DEPTH_BIT,
                 shadowReady ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
                 VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                 shadowReady ? VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_2_NONE,
                 shadowReady ? VK_ACCESS_2_SHADER_SAMPLED_READ_BIT : 0, depthStages, depthAccess);

    VkRenderingAttachmentInfo depth{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    depth.imageView = shadowMap.view;
    depth.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    depth.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depth.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    depth.clearValue.depthStencil = {1, 0};
    const VkExtent2D extent{shadowSize, shadowSize};
    VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
    rendering.renderArea = {{0, 0}, extent};
    rendering.layerCount = 1;
    rendering.pDepthAttachment = &depth;
    vkCmdBeginRendering(command, &rendering);
    setViewport(command, extent);
    vkCmdSetDepthBias(command, bias, 0, bias * 0.75f);
    drawMeshes(command, shadowPipeline);
    vkCmdEndRendering(command);

    imageBarrier(command, shadowMap.image, VK_IMAGE_ASPECT_DEPTH_BIT,
                 VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
                 depthStages, depthAccess,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    shadowReady = true;
}

void Scene::draw(VkCommandBuffer command) {
    setViewport(command, context.swapchain_extent);
    drawMeshes(command, mainPipeline);
}

std::unique_ptr<Scene> scene;
Settings settings;

}

namespace application {

bool initialize(const std::filesystem::path& directory) {
    scene = std::make_unique<Scene>(directory);
    return true;
}

void shutdown() {
    scene.reset();
}

void update(double) {
    drawControls(settings);
}

void render(const graphics::internal::FrameData& frame) {
    scene->update(settings);
    VkCommandBuffer command = frame.command_buffer;
    check(vkResetCommandBuffer(command, 0), "reset frame command buffer");
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(vkBeginCommandBuffer(command, &begin), "begin frame command buffer");

    if constexpr (lab == 4) {
        scene->drawShadow(command, settings.depthBias);
    }

    VkClearValue clear[2]{};
    clear[0].color = {{0.024f, 0.035f, 0.055f, 1}};
    clear[1].depthStencil = {1, 0};
    VkRenderPassBeginInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    pass.renderPass = context.render_pass;
    pass.framebuffer = frame.framebuffer;
    pass.renderArea.extent = context.swapchain_extent;
    pass.clearValueCount = 2;
    pass.pClearValues = clear;
    vkCmdBeginRenderPass(command, &pass, VK_SUBPASS_CONTENTS_INLINE);
    scene->draw(command);
    vkCmdEndRenderPass(command);
    check(vkEndCommandBuffer(command), "finish frame command buffer");
}

}
