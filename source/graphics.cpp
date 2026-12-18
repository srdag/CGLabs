#include "graphics.hpp"
#include "graphics_internal.hpp"

#include <cstring>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace graphics {

void check(VkResult result, const char* message) {
    if (result != VK_SUCCESS) {
        throw std::runtime_error(std::string(message) + " (VkResult " + std::to_string(result) + ")");
    }
}

namespace {

Buffer allocateBuffer(VkDeviceSize size, VkBufferUsageFlags usage, bool deviceLocal) {
    VkBufferCreateInfo bufferInfo{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bufferInfo.size = size;
    bufferInfo.usage = usage;

    VmaAllocationCreateInfo allocation{};
    allocation.usage = VMA_MEMORY_USAGE_AUTO;
    if (deviceLocal) {
        allocation.requiredFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    } else {
        allocation.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT
                         | VMA_ALLOCATION_CREATE_MAPPED_BIT;
        allocation.requiredFlags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT
                                 | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    }

    Buffer result;
    VmaAllocationInfo info{};
    check(vmaCreateBuffer(internal::context.allocator, &bufferInfo, &allocation,
                          &result.buffer, &result.allocation, &info), "create buffer");
    result.mapped = info.pMappedData;
    return result;
}

}

Buffer createBuffer(VkDeviceSize size, VkBufferUsageFlags usage, const void* data) {
    Buffer result = allocateBuffer(size, usage, false);
    if (data) {
        std::memcpy(result.mapped, data, size);
    }
    return result;
}

Buffer createDeviceBuffer(VkDeviceSize size, VkBufferUsageFlags usage, const void* data) {
    Buffer staging = createBuffer(size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, data);
    Buffer result;
    try {
        result = allocateBuffer(size, usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT, true);
        runUpload([&](VkCommandBuffer command) {
            VkBufferCopy copy{0, 0, size};
            vkCmdCopyBuffer(command, staging.buffer, result.buffer, 1, &copy);

            VkMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
            barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
            barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
            barrier.dstStageMask = VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT;
            barrier.dstAccessMask = VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_2_INDEX_READ_BIT;
            VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            dependency.memoryBarrierCount = 1;
            dependency.pMemoryBarriers = &barrier;
            vkCmdPipelineBarrier2(command, &dependency);
        });
    } catch (...) {
        destroyBuffer(result);
        destroyBuffer(staging);
        throw;
    }
    destroyBuffer(staging);
    return result;
}

void destroyBuffer(Buffer& buffer) {
    vmaDestroyBuffer(internal::context.allocator, buffer.buffer, buffer.allocation);
    buffer = {};
}

Image createImage(uint32_t width, uint32_t height, VkFormat format,
                  VkImageUsageFlags usage, VkImageAspectFlags aspect) {
    auto& context = internal::context;
    VkImageCreateInfo imageInfo{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.format = format;
    imageInfo.extent = {width, height, 1};
    imageInfo.mipLevels = 1;
    imageInfo.arrayLayers = 1;
    imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageInfo.usage = usage;

    VmaAllocationCreateInfo allocation{};
    allocation.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    allocation.requiredFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    Image image;
    check(vmaCreateImage(context.allocator, &imageInfo, &allocation, &image.image,
                         &image.allocation, nullptr), "create image");

    VkImageViewCreateInfo viewInfo{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    viewInfo.image = image.image;
    viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
    viewInfo.format = format;
    viewInfo.subresourceRange = {aspect, 0, 1, 0, 1};
    VkResult result = vkCreateImageView(context.device, &viewInfo, nullptr, &image.view);
    if (result != VK_SUCCESS) {
        destroyImage(image);
        check(result, "create image view");
    }
    return image;
}

void destroyImage(Image& image) {
    auto& context = internal::context;
    vkDestroyImageView(context.device, image.view, nullptr);
    vmaDestroyImage(context.allocator, image.image, image.allocation);
    image = {};
}

void runUpload(const std::function<void(VkCommandBuffer)>& record) {
    auto& context = internal::context;
    VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    poolInfo.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    poolInfo.queueFamilyIndex = context.graphics_queue_index;
    VkCommandPool pool{};
    check(vkCreateCommandPool(context.device, &poolInfo, nullptr, &pool), "create upload command pool");
    try {
        VkCommandBufferAllocateInfo allocation{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        allocation.commandPool = pool;
        allocation.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocation.commandBufferCount = 1;
        VkCommandBuffer command{};
        check(vkAllocateCommandBuffers(context.device, &allocation, &command), "allocate upload commands");

        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check(vkBeginCommandBuffer(command, &begin), "begin upload commands");
        record(command);
        check(vkEndCommandBuffer(command), "finish upload commands");

        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &command;
        check(vkQueueSubmit(context.graphics_queue, 1, &submit, VK_NULL_HANDLE), "submit upload");
        check(vkQueueWaitIdle(context.graphics_queue), "wait for upload");
    } catch (...) {
        vkDestroyCommandPool(context.device, pool, nullptr);
        throw;
    }
    vkDestroyCommandPool(context.device, pool, nullptr);
}

VkShaderModule loadShaderModule(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        throw std::runtime_error("Cannot open shader " + path.filename().string());
    }
    std::streamoff size = file.tellg();
    if (size <= 0 || size % 4 != 0) {
        throw std::runtime_error("Invalid shader file");
    }
    std::vector<uint32_t> words(static_cast<size_t>(size) / 4);
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(words.data()), size)) {
        throw std::runtime_error("Cannot read shader file");
    }
    VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    info.codeSize = static_cast<size_t>(size);
    info.pCode = words.data();
    VkShaderModule shader{};
    check(vkCreateShaderModule(internal::context.device, &info, nullptr, &shader), "create shader");
    return shader;
}

}
