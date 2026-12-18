#include "texture_reader.hpp"

#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include <stb_image.h>

TexturePixels loadTexturePixels(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error("Cannot open texture.png");
    }

    std::vector<unsigned char> bytes(
        (std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>()
    );
    TexturePixels texture{};
    std::unique_ptr<unsigned char, decltype(&stbi_image_free)> pixels(
        stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()),
                              &texture.width, &texture.height, nullptr, STBI_rgb_alpha),
        stbi_image_free
    );
    if (!pixels) {
        throw std::runtime_error("Cannot decode texture.png");
    }
    texture.rgba.assign(pixels.get(), pixels.get() + texture.width * texture.height * 4);
    return texture;
}
