#ifndef IMAGE_HPP
#define IMAGE_HPP

#include <stb_image.h>
#include <stb_image_write.h>

#include <algorithm>
#include <vector>

/// @brief Simple image class for loading and saving images
/// This class stores image data as unsigned char (8 bits per channel)
struct Image {
    int width{}, height{}, channels{};
    std::vector<unsigned char> data{};

    bool loadFromMemory(const char *buffer, size_t len) {
        int n;
        unsigned char *imgData = stbi_load_from_memory(reinterpret_cast<const unsigned char *>(buffer),
                                                       static_cast<int>(len), &width, &height, &n, 0);
        channels = n;
        if (imgData) {
            data = std::vector<unsigned char>(imgData, imgData + width * height * n);
            stbi_image_free(imgData);
            return true;
        }
        width = 0;
        height = 0;
        channels = 0;
        data.clear();
        return false;
    }

    bool load(const char *filename) {
        int n;
        unsigned char *imgData = stbi_load(filename, &width, &height, &n, 0);
        channels = n;
        if (imgData) {
            data = std::vector<unsigned char>(imgData, imgData + width * height * n);
            stbi_image_free(imgData);
            return true;
        }
        width = 0;
        height = 0;
        channels = 0;
        data.clear();
        return false;
    }

    bool save(const char *filename) const {
        return stbi_write_png(filename, width, height, channels, data.data(), width * channels);
    }
};

/// @brief Simple texture class
/// This class stores texture data as floats in [0,1] range with four channels (RGBA)
struct Texture {
    enum class WrapMode { Repeat, ClampToEdge } wrapS{WrapMode::Repeat}, wrapT{WrapMode::Repeat};

    int width{}, height{};
    /// @brief Texture data stored as floats in [0,1] range, with four channels per pixel (RGBA)
    std::vector<float> data{};

    Texture() = default;

    explicit Texture(const Image img) {
        width = img.width;
        height = img.height;
        data.resize(width * height * 4, 1.0f); // initialize with 1.0 for alpha channel
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                int imgIndex = (y * width + x) * img.channels;
                int texIndex = (y * width + x) * 4;
                for (int c = 0; c < img.channels; ++c) {
                    data[texIndex + c] = static_cast<float>(img.data[imgIndex + c]) / 255.0f;
                }
            }
        }
    }

    bool loadFromMemory(const char *buffer, size_t len) {
        Image img;
        img.loadFromMemory(buffer, len);
        if (img.data.empty()) {
            return false;
        }
        *this = Texture(img);
        return true;
    }

    bool load(const char *filename) {
        Image img;
        img.load(filename);
        if (img.data.empty()) {
            return false;
        }
        *this = Texture(img);
        return true;
    }

    bool save(const char *filename) const {
        return toImage().save(filename);
    }

    Texture(int width, int height) : width(width), height(height) {
        data.resize(width * height * 4, 1.0f); // initialize with 1.0 for alpha channel
    }

    Image toImage() const {
        Image img;
        img.width = width;
        img.height = height;
        img.channels = 4;
        img.data.resize(width * height * 4);
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                int imgIndex = (y * width + x) * 4;
                int texIndex = (y * width + x) * 4;
                for (int c = 0; c < 4; ++c) {
                    img.data[imgIndex + c] =
                        static_cast<unsigned char>(std::clamp(data[texIndex + c], 0.0f, 1.0f) * 255.0f);
                }
            }
        }
        return img;
    }

    glm::vec4 evaluate(glm::vec2 uv) {
        float u = uv.x;
        float v = uv.y;
        // Apply wrapping modes
        if (wrapS == WrapMode::Repeat) {
            u = u - std::floor(u);
        } else if (wrapS == WrapMode::ClampToEdge) {
            u = std::clamp(u, 0.0f, 1.0f);
        }
        if (wrapT == WrapMode::Repeat) {
            v = v - std::floor(v);
        } else if (wrapT == WrapMode::ClampToEdge) {
            v = std::clamp(v, 0.0f, 1.0f);
        }
        int x = static_cast<int>(u * width) % width;
        int y = static_cast<int>(v * height) % height;
        if (x < 0)
            x += width;
        if (y < 0)
            y += height;
        int index = (y * width + x) * 4;
        return glm::vec4(data[index], data[index + 1], data[index + 2], data[index + 3]);
    }
};

#endif // IMAGE_HPP