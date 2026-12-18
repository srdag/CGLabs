#pragma once

#include <filesystem>

#include "graphics_internal.hpp"

namespace application {

bool initialize(const std::filesystem::path& directory);
void shutdown();
void update(double time);
void render(const graphics::internal::FrameData& frame);

}
