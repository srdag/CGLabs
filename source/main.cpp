#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

#ifndef GLFW_INCLUDE_NONE
#define GLFW_INCLUDE_NONE
#endif
#include <GLFW/glfw3.h>

#include <imgui.h>
#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_vulkan.h>

#include "application.hpp"
#include "graphics_internal.hpp"

int main(int argc, char** argv) {
	if (argc == 0 || !glfwInit()) {
		std::cerr << "Failed to initialize GLFW\n";
		return EXIT_FAILURE;
	}
	glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
	const auto title = "CG Lab " + std::to_string(LAB) + " - Octahedron";
	GLFWwindow* window = glfwCreateWindow(1280, 720, title.c_str(), nullptr, nullptr);
	if (!window) {
		std::cerr << "Failed to create a window\n";
		glfwTerminate();
		return EXIT_FAILURE;
	}

	ImGui::CreateContext();
	ImGui::GetIO().IniFilename = nullptr;
	if (!ImGui_ImplGlfw_InitForVulkan(window, true)) {
		std::cerr << "Failed to initialize ImGui for GLFW\n";
		ImGui::DestroyContext();
		glfwDestroyWindow(window);
		glfwTerminate();
		return EXIT_FAILURE;
	}

	int status = EXIT_SUCCESS;
	bool application_started = false;
	try {
		if (!graphics::internal::initialize(window)) {
			throw std::runtime_error("Failed to initialize graphics");
		}
		auto directory = std::filesystem::absolute(argv[0]).parent_path();
		application_started = true;
		if (!application::initialize(directory)) {
			throw std::runtime_error("Failed to initialize the application");
		}

		while (!glfwWindowShouldClose(window)) {
			glfwPollEvents();
			if (glfwWindowShouldClose(window)) {
				break;
			}
			int width = 0;
			int height = 0;
			glfwGetFramebufferSize(window, &width, &height);
			if (width == 0 || height == 0 || glfwGetWindowAttrib(window, GLFW_ICONIFIED)) {
				glfwWaitEventsTimeout(0.1);
				continue;
			}

			const auto frame = graphics::internal::prepare();
			if (!frame.command_buffer) {
				continue;
			}
			ImGui_ImplVulkan_NewFrame();
			ImGui_ImplGlfw_NewFrame();
			ImGui::NewFrame();
			application::update(glfwGetTime());
			ImGui::Render();

			application::render(frame);
			graphics::internal::submitAndPresent();
		}
	} catch (const std::exception& error) {
		std::cerr << error.what() << '\n';
		status = EXIT_FAILURE;
	}

	if (application_started) {
		application::shutdown();
	}
	graphics::internal::shutdown();
	ImGui_ImplGlfw_Shutdown();
	ImGui::DestroyContext();
	glfwDestroyWindow(window);
	glfwTerminate();
	return status;
}
