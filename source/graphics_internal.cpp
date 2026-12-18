#include "graphics_internal.hpp"

#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <vulkan/vulkan.h>

#ifndef GLFW_INCLUDE_NONE
#define GLFW_INCLUDE_NONE
#endif
#include <GLFW/glfw3.h>
#include <VkBootstrap.h>
#include <backends/imgui_impl_vulkan.h>

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable: 4100 4189 4324)
#endif
#define VMA_IMPLEMENTATION
#include <vk_mem_alloc.h>
#ifdef _MSC_VER
#pragma warning(pop)
#endif

namespace graphics::internal {

Context context{};

namespace {

GLFWwindow* main_window;
vkb::Instance vk_instance;
VkSurfaceKHR vk_surface;
VkQueue vk_present_queue;
uint32_t vk_present_queue_index;

vkb::Swapchain vk_swapchain;
std::vector<VkImageView> vk_swapchain_views;
std::vector<VkFramebuffer> vk_framebuffers;
std::vector<VkFramebuffer> vk_imgui_framebuffers;
uint32_t vk_swapchain_current_image;
int framebuffer_width;
int framebuffer_height;
bool swapchain_needs_rebuild;

VkFormat vk_depth_format;
VkImage vk_depth_image;
VkImageView vk_depth_view;
VmaAllocation vma_depth_allocation;

VkSemaphore vk_image_available;
std::vector<VkSemaphore> vk_render_finished;
VkFence vk_frame_fence;
VkRenderPass vk_imgui_render_pass;
VkCommandPool vk_command_pool;
VkCommandBuffer vk_scene_command_buffer;
VkCommandBuffer vk_imgui_command_buffer;

void check(VkResult result, const char* message) {
	if (result != VK_SUCCESS) {
		throw std::runtime_error(std::string(message) + " (VkResult " + std::to_string(result) + ")");
	}
}

template<class T>
T check(vkb::Result<T> result, const char* message) {
	if (!result) {
		throw std::runtime_error(std::string(message) + ": " + result.error().message());
	}
	return std::move(result.value());
}

void checkImGui(VkResult result) {
	check(result, "ImGui Vulkan error");
}

void createRenderPasses() {
	const VkAttachmentDescription attachments[] = {
		{
			.format = context.swapchain_format,
			.samples = VK_SAMPLE_COUNT_1_BIT,
			.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
			.storeOp = VK_ATTACHMENT_STORE_OP_STORE,
			.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
			.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
			.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
			.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
		},
		{
			.format = vk_depth_format,
			.samples = VK_SAMPLE_COUNT_1_BIT,
			.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
			.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
			.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
			.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
			.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
			.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
		},
	};
	const VkAttachmentReference color_ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
	const VkAttachmentReference depth_ref{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
	VkSubpassDescription subpass{
		.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
		.colorAttachmentCount = 1,
		.pColorAttachments = &color_ref,
		.pDepthStencilAttachment = &depth_ref,
	};
	constexpr VkPipelineStageFlags scene_stages =
		VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
		VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
		VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
	VkSubpassDependency dependency{
		.srcSubpass = VK_SUBPASS_EXTERNAL,
		.dstSubpass = 0,
		.srcStageMask = scene_stages,
		.dstStageMask = scene_stages,
		.srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
		.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
		                 VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
		                 VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
		.dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT,
	};
	VkRenderPassCreateInfo render_pass{
		.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
		.attachmentCount = 2,
		.pAttachments = attachments,
		.subpassCount = 1,
		.pSubpasses = &subpass,
		.dependencyCount = 1,
		.pDependencies = &dependency,
	};
	check(vkCreateRenderPass(context.device, &render_pass, nullptr, &context.render_pass),
	      "Failed to create scene render pass");

	VkAttachmentDescription gui_attachment = attachments[0];
	gui_attachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
	gui_attachment.initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	gui_attachment.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
	subpass.pDepthStencilAttachment = nullptr;
	dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
	dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
	dependency.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
	dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
	                           VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
	render_pass.attachmentCount = 1;
	render_pass.pAttachments = &gui_attachment;
	check(vkCreateRenderPass(context.device, &render_pass, nullptr, &vk_imgui_render_pass),
	      "Failed to create ImGui render pass");
}

void createDepthBuffer() {
	const VkImageCreateInfo image{
		.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
		.imageType = VK_IMAGE_TYPE_2D,
		.format = vk_depth_format,
		.extent = {context.swapchain_extent.width, context.swapchain_extent.height, 1},
		.mipLevels = 1,
		.arrayLayers = 1,
		.samples = VK_SAMPLE_COUNT_1_BIT,
		.tiling = VK_IMAGE_TILING_OPTIMAL,
		.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
	};
	const VmaAllocationCreateInfo allocation{.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE};
	check(vmaCreateImage(context.allocator, &image, &allocation, &vk_depth_image,
	                     &vma_depth_allocation, nullptr), "Failed to create depth image");

	const VkImageViewCreateInfo view{
		.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
		.image = vk_depth_image,
		.viewType = VK_IMAGE_VIEW_TYPE_2D,
		.format = vk_depth_format,
		.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1},
	};
	check(vkCreateImageView(context.device, &view, nullptr, &vk_depth_view),
	      "Failed to create depth image view");
}

void destroySwapchain() {
	for (VkFramebuffer framebuffer : vk_framebuffers) {
		vkDestroyFramebuffer(context.device, framebuffer, nullptr);
	}
	for (VkFramebuffer framebuffer : vk_imgui_framebuffers) {
		vkDestroyFramebuffer(context.device, framebuffer, nullptr);
	}
	for (VkSemaphore semaphore : vk_render_finished) {
		vkDestroySemaphore(context.device, semaphore, nullptr);
	}
	vk_framebuffers.clear();
	vk_imgui_framebuffers.clear();
	vk_render_finished.clear();
	vkDestroyImageView(context.device, vk_depth_view, nullptr);
	vk_depth_view = VK_NULL_HANDLE;
	if (vk_depth_image) {
		vmaDestroyImage(context.allocator, vk_depth_image, vma_depth_allocation);
		vk_depth_image = VK_NULL_HANDLE;
	}
	if (vk_swapchain.swapchain) {
		vk_swapchain.destroy_image_views(vk_swapchain_views);
		vkb::destroy_swapchain(vk_swapchain);
		vk_swapchain = {};
	}
	vk_swapchain_views.clear();
}

void rebuildSwapchain(int width, int height) {
	if (vk_swapchain.swapchain) {
		check(vkDeviceWaitIdle(context.device), "Failed to wait for the swapchain");
	}
	vkb::SwapchainBuilder builder(context.physical_device, context.device, vk_surface,
	                             context.graphics_queue_index, vk_present_queue_index);
	builder.set_desired_extent(width, height)
	       .set_desired_present_mode(VK_PRESENT_MODE_FIFO_KHR)
	       .set_desired_min_image_count(2)
	       .set_required_min_image_count(2)
	       .set_old_swapchain(vk_swapchain);
	if (vk_swapchain.swapchain) {
		builder.set_desired_format({vk_swapchain.image_format, vk_swapchain.color_space});
	}
	auto next = check(builder.build(), "Failed to create swapchain");
	destroySwapchain();
	vk_swapchain = next;
	if (context.render_pass && vk_swapchain.image_format != context.swapchain_format) {
		throw std::runtime_error("Window surface format changed");
	}
	context.swapchain_format = vk_swapchain.image_format;
	context.swapchain_extent = vk_swapchain.extent;
	vk_swapchain_views = check(vk_swapchain.get_image_views(), "Failed to get swapchain views");
	if (!context.render_pass) {
		createRenderPasses();
	}
	createDepthBuffer();

	vk_framebuffers.resize(vk_swapchain_views.size());
	vk_imgui_framebuffers.resize(vk_swapchain_views.size());
	vk_render_finished.resize(vk_swapchain_views.size());
	const VkSemaphoreCreateInfo semaphore{.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
	for (size_t i = 0; i < vk_swapchain_views.size(); ++i) {
		const VkImageView attachments[]{vk_swapchain_views[i], vk_depth_view};
		VkFramebufferCreateInfo framebuffer{
			.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
			.renderPass = context.render_pass,
			.attachmentCount = 2,
			.pAttachments = attachments,
			.width = context.swapchain_extent.width,
			.height = context.swapchain_extent.height,
			.layers = 1,
		};
		check(vkCreateFramebuffer(context.device, &framebuffer, nullptr, &vk_framebuffers[i]),
		      "Failed to create scene framebuffer");
		framebuffer.renderPass = vk_imgui_render_pass;
		framebuffer.attachmentCount = 1;
		check(vkCreateFramebuffer(context.device, &framebuffer, nullptr, &vk_imgui_framebuffers[i]),
		      "Failed to create ImGui framebuffer");
		check(vkCreateSemaphore(context.device, &semaphore, nullptr, &vk_render_finished[i]),
		      "Failed to create present semaphore");
	}
	framebuffer_width = width;
	framebuffer_height = height;
	swapchain_needs_rebuild = false;
}

void createCommands() {
	const VkCommandPoolCreateInfo pool{
		.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
		.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
		.queueFamilyIndex = context.graphics_queue_index,
	};
	check(vkCreateCommandPool(context.device, &pool, nullptr, &vk_command_pool),
	      "Failed to create command pool");
	const VkCommandBufferAllocateInfo allocation{
		.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
		.commandPool = vk_command_pool,
		.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
		.commandBufferCount = 2,
	};
	VkCommandBuffer buffers[2];
	check(vkAllocateCommandBuffers(context.device, &allocation, buffers),
	      "Failed to allocate command buffers");
	vk_scene_command_buffer = buffers[0];
	vk_imgui_command_buffer = buffers[1];

	const VkSemaphoreCreateInfo semaphore{.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
	check(vkCreateSemaphore(context.device, &semaphore, nullptr, &vk_image_available),
	      "Failed to create acquire semaphore");
	const VkFenceCreateInfo fence{
		.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO,
		.flags = VK_FENCE_CREATE_SIGNALED_BIT,
	};
	check(vkCreateFence(context.device, &fence, nullptr, &vk_frame_fence),
	      "Failed to create frame fence");
}

bool initializeImGui() {
	ImGui_ImplVulkan_InitInfo info{
		.ApiVersion = VK_API_VERSION_1_3,
		.Instance = vk_instance.instance,
		.PhysicalDevice = context.physical_device,
		.Device = context.device,
		.QueueFamily = context.graphics_queue_index,
		.Queue = context.graphics_queue,
		.DescriptorPoolSize = IMGUI_IMPL_VULKAN_MINIMUM_SAMPLED_IMAGE_POOL_SIZE,
		.MinImageCount = 2,
		.ImageCount = vk_swapchain.image_count,
		.PipelineInfoMain = {.RenderPass = vk_imgui_render_pass},
		.CheckVkResultFn = checkImGui,
	};
	return ImGui_ImplVulkan_Init(&info);
}

void drawImGui() {
	check(vkResetCommandBuffer(vk_imgui_command_buffer, 0), "Failed to reset ImGui commands");
	const VkCommandBufferBeginInfo begin{
		.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
		.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
	};
	check(vkBeginCommandBuffer(vk_imgui_command_buffer, &begin), "Failed to begin ImGui commands");
	const VkRenderPassBeginInfo render_pass{
		.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
		.renderPass = vk_imgui_render_pass,
		.framebuffer = vk_imgui_framebuffers[vk_swapchain_current_image],
		.renderArea = {.extent = context.swapchain_extent},
	};
	vkCmdBeginRenderPass(vk_imgui_command_buffer, &render_pass, VK_SUBPASS_CONTENTS_INLINE);
	ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), vk_imgui_command_buffer);
	vkCmdEndRenderPass(vk_imgui_command_buffer);
	check(vkEndCommandBuffer(vk_imgui_command_buffer), "Failed to end ImGui commands");
}

}

bool initialize(GLFWwindow* const window) {
	main_window = window;
	uint32_t extension_count = 0;
	const char** extensions = glfwGetRequiredInstanceExtensions(&extension_count);
	vkb::InstanceBuilder instance_builder;
	instance_builder.require_api_version(1, 3).enable_extensions(extension_count, extensions);
#ifndef NDEBUG
	instance_builder.request_validation_layers().use_default_debug_messenger();
#endif
	vk_instance = check(instance_builder.build(), "Failed to create a Vulkan 1.3 instance");
	check(glfwCreateWindowSurface(vk_instance.instance, window, nullptr, &vk_surface),
	      "Failed to create the window surface");

	const VkPhysicalDeviceVulkan13Features features{
		.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
		.synchronization2 = VK_TRUE,
		.dynamicRendering = VK_TRUE,
	};
	auto physical_device = check(vkb::PhysicalDeviceSelector(vk_instance, vk_surface)
		.set_minimum_version(1, 3)
		.set_required_features_13(features)
		.select(), "No compatible Vulkan 1.3 device");
	auto device = check(vkb::DeviceBuilder(physical_device).build(), "Failed to create a Vulkan device");

	context.device = device.device;
	context.physical_device = physical_device.physical_device;
	context.graphics_queue = check(device.get_queue(vkb::QueueType::graphics), "Graphics queue unavailable");
	context.graphics_queue_index = check(device.get_queue_index(vkb::QueueType::graphics),
	                                     "Graphics queue family unavailable");
	vk_present_queue = check(device.get_queue(vkb::QueueType::present), "Present queue unavailable");
	vk_present_queue_index = check(device.get_queue_index(vkb::QueueType::present),
	                               "Present queue family unavailable");

	const VmaAllocatorCreateInfo allocator{
		.physicalDevice = context.physical_device,
		.device = context.device,
		.instance = vk_instance.instance,
		.vulkanApiVersion = VK_API_VERSION_1_3,
	};
	check(vmaCreateAllocator(&allocator, &context.allocator), "Failed to create Vulkan Memory Allocator");
	for (VkFormat format : {VK_FORMAT_D32_SFLOAT, VK_FORMAT_D16_UNORM}) {
		VkFormatProperties properties{};
		vkGetPhysicalDeviceFormatProperties(context.physical_device, format, &properties);
		if (properties.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) {
			vk_depth_format = format;
			break;
		}
	}
	if (!vk_depth_format) {
		throw std::runtime_error("No supported depth buffer format");
	}

	int width = 0;
	int height = 0;
	glfwGetFramebufferSize(window, &width, &height);
	rebuildSwapchain(width, height);
	createCommands();
	return initializeImGui();
}

void shutdown() {
	if (context.device) {
		vkDeviceWaitIdle(context.device);
		if (ImGui::GetIO().BackendRendererUserData) {
			ImGui_ImplVulkan_Shutdown();
		}
		destroySwapchain();
		vkDestroyRenderPass(context.device, vk_imgui_render_pass, nullptr);
		vkDestroyRenderPass(context.device, context.render_pass, nullptr);
		vkDestroyCommandPool(context.device, vk_command_pool, nullptr);
		vkDestroyFence(context.device, vk_frame_fence, nullptr);
		vkDestroySemaphore(context.device, vk_image_available, nullptr);
		if (context.allocator) {
			vmaDestroyAllocator(context.allocator);
		}
		vkDestroyDevice(context.device, nullptr);
	}
	if (vk_instance.instance) {
		vkb::destroy_surface(vk_instance, vk_surface);
		vkb::destroy_instance(vk_instance);
	}
}

FrameData prepare() {
	int width = 0;
	int height = 0;
	glfwGetFramebufferSize(main_window, &width, &height);
	if (width == 0 || height == 0) {
		return {};
	}
	if (swapchain_needs_rebuild || framebuffer_width != width || framebuffer_height != height) {
		rebuildSwapchain(width, height);
	}
	check(vkWaitForFences(context.device, 1, &vk_frame_fence, VK_TRUE, UINT64_MAX),
	      "Failed to wait for frame");
	VkResult acquired = vkAcquireNextImageKHR(context.device, vk_swapchain.swapchain, UINT64_MAX,
	                                         vk_image_available, VK_NULL_HANDLE,
	                                         &vk_swapchain_current_image);
	if (acquired == VK_ERROR_OUT_OF_DATE_KHR) {
		swapchain_needs_rebuild = true;
		return {};
	}
	if (acquired == VK_SUBOPTIMAL_KHR) {
		swapchain_needs_rebuild = true;
	} else {
		check(acquired, "Failed to acquire swapchain image");
	}
	return {vk_framebuffers[vk_swapchain_current_image], vk_scene_command_buffer};
}

void submitAndPresent() {
	drawImGui();
	const VkPipelineStageFlags stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
	const VkCommandBuffer buffers[]{vk_scene_command_buffer, vk_imgui_command_buffer};
	const VkSemaphore finished = vk_render_finished[vk_swapchain_current_image];
	const VkSubmitInfo submit{
		.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
		.waitSemaphoreCount = 1,
		.pWaitSemaphores = &vk_image_available,
		.pWaitDstStageMask = &stage,
		.commandBufferCount = 2,
		.pCommandBuffers = buffers,
		.signalSemaphoreCount = 1,
		.pSignalSemaphores = &finished,
	};
	check(vkResetFences(context.device, 1, &vk_frame_fence), "Failed to reset frame fence");
	check(vkQueueSubmit(context.graphics_queue, 1, &submit, vk_frame_fence), "Failed to submit frame");

	const VkPresentInfoKHR present{
		.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
		.waitSemaphoreCount = 1,
		.pWaitSemaphores = &finished,
		.swapchainCount = 1,
		.pSwapchains = &vk_swapchain.swapchain,
		.pImageIndices = &vk_swapchain_current_image,
	};
	VkResult result = vkQueuePresentKHR(vk_present_queue, &present);
	if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR) {
		swapchain_needs_rebuild = true;
	} else {
		check(result, "Failed to present image");
	}
}

}
