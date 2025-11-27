#ifndef RT_RENDERER_HPP
#define RT_RENDERER_HPP

#include "camera.hpp"
#include "object.hpp"

struct Light {
    glm::vec3 position;
    glm::vec3 intensity;
};

struct Scene {
    glm::vec3 backgroundColor{0.2f, 0.7f, 0.8f};
    int maxDepth{5};
    float epsilon{1e-4f};

    std::vector<std::unique_ptr<Object>> objects;
    std::vector<std::unique_ptr<Light>> lights;
};

struct RayTracingRenderer {
    void render(const Scene &scene, const Camera &camera, float fovY, Texture &framebuffer);
};

#endif
