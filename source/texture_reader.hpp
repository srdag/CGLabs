#pragma once

#include <filesystem>
#include <vector>

struct TexturePixels {
    int width;
    int height;
    std::vector<unsigned char> rgba;
};

TexturePixels loadTexturePixels(const std::filesystem::path& path);
