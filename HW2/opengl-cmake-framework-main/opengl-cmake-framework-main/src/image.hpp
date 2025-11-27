#ifndef IMAGE_HPP
#define IMAGE_HPP

#include <stb_image.h>
#include <vector>

struct Image {
    int width{}, height{}, channels{};
    std::vector<unsigned char> data{};

    void loadFromMemory(const char *buffer, size_t len) {
        int n;
        unsigned char *imgData = stbi_load_from_memory(
            reinterpret_cast<const unsigned char *>(buffer), static_cast<int>(len), &width, &height, &n, 0);
        channels = n;
        if (imgData) {
            data = std::vector<unsigned char>(imgData, imgData + width * height * n);
            stbi_image_free(imgData);
        } else {
            width = 0;
            height = 0;
            channels = 0;
            data.clear();
        }
    }

    void load(const char *filename) {
        int n;
        unsigned char *imgData = stbi_load(filename, &width, &height, &n, 0);
        channels = n;
        if (imgData) {
            data = std::vector<unsigned char>(imgData, imgData + width * height * n);
            stbi_image_free(imgData);
        } else {
            width = 0;
            height = 0;
            channels = 0;
            data.clear();
        }
    }
};

#endif // IMAGE_HPP