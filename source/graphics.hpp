#pragma once

#include <filesystem>
#include <functional>

#include <vulkan/vulkan_core.h>
#include <vk_mem_alloc.h>

namespace graphics {

struct Buffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VmaAllocation allocation = VK_NULL_HANDLE;
    void* mapped = nullptr;
};

struct Image {
    VkImage image = VK_NULL_HANDLE;
    VmaAllocation allocation = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
};

void check(VkResult result, const char* message);
Buffer createBuffer(VkDeviceSize size, VkBufferUsageFlags usage, const void* data = nullptr);
Buffer createDeviceBuffer(VkDeviceSize size, VkBufferUsageFlags usage, const void* data);
void destroyBuffer(Buffer& buffer);
Image createImage(uint32_t width, uint32_t height, VkFormat format,
                  VkImageUsageFlags usage, VkImageAspectFlags aspect);
void destroyImage(Image& image);
void runUpload(const std::function<void(VkCommandBuffer)>& record);
VkShaderModule loadShaderModule(const std::filesystem::path& path);

}
