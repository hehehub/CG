#ifndef OBJECT_HPP
#define OBJECT_HPP

#include "image.hpp"

#include <glm/ext/scalar_constants.hpp>
#include <glm/glm.hpp>

#include <cmath>
#include <iostream>
#include <limits>
#include <memory>
#include <vector>

enum class MaterialType {
    Diffuse,
    Reflective,
    ReflectiveAndRefractive,
};

struct Material {
    MaterialType type{MaterialType::Diffuse};
    std::unique_ptr<Texture> diffuseTexture;
    float Kd{0.8f}, Ks{0.2f};
    float shininess{10.0f};
    float ior{1.0f};

    glm::vec3 evaluateDiffuseColor(const glm::vec2 &texCoords) const {
        if (diffuseTexture) {
            glm::vec4 texColor = diffuseTexture->evaluate(texCoords);
            return glm::vec3(texColor);
        } else {
            return glm::vec3(1.0f, 1.0f, 1.0f);
        }
    }
};

struct Object {
    struct Intersection {
        float t;
        uint32_t primitiveIndex;
        glm::vec2 primitiveUv;
    };

    /// @brief Intersect a ray with the object
    /// @param rayOrigin The origin of the ray
    /// @param rayDirection The direction of the ray
    /// @param intersection The intersection information (output). Only valid if the function returns true.
    /// @return True if the ray intersects the object, false otherwise
    virtual bool intersect(const glm::vec3 &rayOrigin, const glm::vec3 &rayDirection,
                           Intersection &intersection) const = 0;

    virtual void querySurfaceProperties(const glm::vec3 &position, const Intersection &intersection, glm::vec3 &normal,
                                        glm::vec2 &texCoords) const = 0;

    Material material;
};

struct TriangleMeshObject : public Object {
    struct Vertex {
        glm::vec3 position;
        glm::vec3 normal;
        glm::vec2 texCoord;
    };
    std::vector<Vertex> vertices;
    struct Triangle {
        unsigned int v0, v1, v2;
    };
    std::vector<Triangle> triangles;

    TriangleMeshObject(Material mat, std::vector<Vertex> verts, std::vector<Triangle> tris)
        : vertices(std::move(verts)), triangles(std::move(tris)) {
        material = std::move(mat);
        // TODO You can preprocess the mesh here (e.g., build a BVH for faster intersection)
    }

    static bool rayTriangleIntersect(const glm::vec3 &v0, const glm::vec3 &v1, const glm::vec3 &v2,
                                     const glm::vec3 &orig, const glm::vec3 &dir, float &tnear, float &u, float &v) {
        // TODO: Implement this function that tests whether the triangle
        // that's specified bt v0, v1 and v2 intersects with the ray (whose origin is *orig* and direction is *dir*)
        // Also don't forget to update tnear, u and v.
        return false;
    }

    virtual bool intersect(const glm::vec3 &rayOrigin, const glm::vec3 &rayDirection,
                           Intersection &intersection) const override {
        bool intersect = false;
        float tnear = std::numeric_limits<float>::max();
        for (uint32_t k = 0; k < triangles.size(); ++k) {
            const glm::vec3 &v0 = vertices[triangles[k].v0].position;
            const glm::vec3 &v1 = vertices[triangles[k].v1].position;
            const glm::vec3 &v2 = vertices[triangles[k].v2].position;
            float t, u, v;
            if (rayTriangleIntersect(v0, v1, v2, rayOrigin, rayDirection, t, u, v) && t < tnear) {
                tnear = t;
                intersection.t = t;
                intersection.primitiveUv = glm::vec2(u, v);
                intersection.primitiveIndex = k;
                intersect = true;
            }
        }
        return intersect;
    }

    virtual void querySurfaceProperties(const glm::vec3 &position, const Intersection &intersection, glm::vec3 &normal,
                                        glm::vec2 &texCoords) const override {
        const Triangle &tri = triangles[intersection.primitiveIndex];
        const Vertex &v0 = vertices[tri.v0];
        const Vertex &v1 = vertices[tri.v1];
        const Vertex &v2 = vertices[tri.v2];

        // Barycentric coordinates
        float u = intersection.primitiveUv.x;
        float v = intersection.primitiveUv.y;
        float w = 1.0f - u - v;

        // Interpolate normal
        normal = glm::normalize(u * v1.normal + v * v2.normal + w * v0.normal);

        // Interpolate texture coordinates
        texCoords = u * v1.texCoord + v * v2.texCoord + w * v0.texCoord;
    }
};

/// @brief A simple sphere object
/// We provide this as an example for how to implement an Object subclass.
struct SphereObject : public Object {
    glm::vec3 center;
    float radius;

    SphereObject(Material mat, const glm::vec3 &c, float r) : center(c), radius(r) {
        material = std::move(mat);
    }

    bool intersect(const glm::vec3 &rayOrigin, const glm::vec3 &rayDirection,
                   Intersection &intersection) const override {
        glm::vec3 oc = rayOrigin - center;
        float a = glm::dot(rayDirection, rayDirection);
        float b = 2.0f * glm::dot(oc, rayDirection);
        float c = glm::dot(oc, oc) - radius * radius;
        float discriminant = b * b - 4 * a * c;
        if (discriminant < 0) {
            return false;
        } else {
            // t = (-b - sqrt(discriminant)) / (2.0f * a);
            // return true;
            float sqrt_disc = sqrt(discriminant);
            float t0 = (-b - sqrt_disc) / (2.0f * a);
            float t1 = (-b + sqrt_disc) / (2.0f * a);
            if (t0 > t1) {
                std::swap(t0, t1);
            }
            if (t0 < 0) {
                t0 = t1;
            }
            if (t0 > 0) {
                intersection.t = t0;
                intersection.primitiveIndex = 0; // Not used for sphere
                intersection.primitiveUv = glm::vec2(0.0f);
                return true;
            }
        }
        return false;
    }

    void querySurfaceProperties(const glm::vec3 &position, const Intersection &intersection, glm::vec3 &normal,
                                glm::vec2 &texCoords) const override {
        normal = glm::normalize(position - center);
        // Spherical coordinates for texture mapping
        float u = 0.5f + (std::atan2(normal.z, normal.x) / (2.0f * glm::pi<float>()));
        float v = 0.5f - (std::asin(normal.y) / glm::pi<float>());
        texCoords = glm::vec2(u, v);
    }
};

#endif
