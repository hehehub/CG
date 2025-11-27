/**
 * rt_renderer.cpp  — BVH 加速版 (替换整个文件)
 *
 * 特点：
 *  - 把场景中所有 TriangleMeshObject 的三角形扁平化为一个三角形数组
 *  - 基于三角形重心做中位划分构建 BVH（递归，leaf size=8）
 *  - 使用显式栈遍历 BVH + AABB test + Möller–Trumbore 精确相交
 *  - 兼容你的 Material::evaluateDiffuseColor(st) 接口
 *  - 修复 fresnel clamp 参数顺序，避免无限递归（使用 depth）
 *
 * 使用：替换原来的 rt_renderer.cpp，重新编译。
 */

#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <stack>
#include <vector>

#include "object.hpp" // TriangleMeshObject, SphereObject, Material
#include "rt_renderer.hpp"

constexpr float kInfinity = std::numeric_limits<float>::max();

/* ---------------------------
   基础数学工具 & Fresnel/Refract
   --------------------------- */
float fresnel(const glm::vec3 &I, const glm::vec3 &N, const float &ior) {
    float cosi = glm::clamp(glm::dot(I, N), -1.0f, 1.0f);
    float etai = 1.f, etat = ior;
    if (cosi > 0.f)
        std::swap(etai, etat);
    float sint = etai / etat * sqrtf(std::max(0.f, 1.f - cosi * cosi));
    if (sint >= 1.f)
        return 1.f;
    float cost = sqrtf(std::max(0.f, 1.f - sint * sint));
    cosi = fabsf(cosi);
    float Rs = ((etat * cosi) - (etai * cost)) / ((etat * cosi) + (etai * cost));
    float Rp = ((etai * cosi) - (etat * cost)) / ((etai * cosi) + (etat * cost));
    return (Rs * Rs + Rp * Rp) * 0.5f;
}

glm::vec3 refract1(const glm::vec3 &I, const glm::vec3 &N, const float &ior) {
    float cosi = glm::clamp(glm::dot(I, N), -1.f, 1.f);
    float etai = 1.f, etat = ior;
    glm::vec3 n = N;
    if (cosi < 0) {
        cosi = -cosi;
    } else {
        std::swap(etai, etat);
        n = -N;
    }
    float eta = etai / etat;
    float k = 1 - eta * eta * (1 - cosi * cosi);
    return k < 0 ? glm::vec3(0.0f) : eta * I + (eta * cosi - sqrtf(k)) * n;
}

/* ---------------------------
   扁平化三角数据结构
   --------------------------- */
struct TriRecord {
    glm::vec3 v0, v1, v2;
    glm::vec3 n0, n1, n2;
    glm::vec2 uv0, uv1, uv2;
    Material *material; // 指向 Triangle 所属材质（注意 lifetime：scene 的 material 必须活到 render 完）
    glm::vec3 centroid;
};

struct AABB {
    glm::vec3 min, max;
    AABB() {
        min = glm::vec3(std::numeric_limits<float>::infinity());
        max = glm::vec3(-std::numeric_limits<float>::infinity());
    }
    void expand(const glm::vec3 &p) {
        min = glm::min(min, p);
        max = glm::max(max, p);
    }
    void expand(const AABB &b) {
        min = glm::min(min, b.min);
        max = glm::max(max, b.max);
    }
    glm::vec3 center() const {
        return (min + max) * 0.5f;
    }
    int longestAxis() const {
        glm::vec3 diag = max - min;
        if (diag.x >= diag.y && diag.x >= diag.z)
            return 0;
        if (diag.y >= diag.x && diag.y >= diag.z)
            return 1;
        return 2;
    }
};

static inline bool intersectAABB(const AABB &b, const glm::vec3 &orig, const glm::vec3 &invDir, const int dirIsNeg[3]) {
    // slab method using precomputed invDir and dir sign
    float tmin = ((dirIsNeg[0] ? b.max.x : b.min.x) - orig.x) * invDir.x;
    float tmax = ((dirIsNeg[0] ? b.min.x : b.max.x) - orig.x) * invDir.x;
    float tymin = ((dirIsNeg[1] ? b.max.y : b.min.y) - orig.y) * invDir.y;
    float tymax = ((dirIsNeg[1] ? b.min.y : b.max.y) - orig.y) * invDir.y;
    if ((tmin > tymax) || (tymin > tmax))
        return false;
    if (tymin > tmin)
        tmin = tymin;
    if (tymax < tmax)
        tmax = tymax;
    float tzmin = ((dirIsNeg[2] ? b.max.z : b.min.z) - orig.z) * invDir.z;
    float tzmax = ((dirIsNeg[2] ? b.min.z : b.max.z) - orig.z) * invDir.z;
    if ((tmin > tzmax) || (tzmin > tmax))
        return false;
    return true;
}

/* ---------------------------
   BVH 节点
   --------------------------- */
struct BVHNode {
    AABB bounds;
    int left = -1, right = -1; // child indices, -1 表示无
    int start = 0, count = 0;  // 对于叶子：三角形索引范围 [start, start+count)
    bool isLeaf() const {
        return count > 0;
    }
};

class BVHAccel {
  public:
    std::vector<TriRecord> tris;
    std::vector<int> triIndices; // 索引到 tris
    std::vector<BVHNode> nodes;

    // 参数
    int maxLeafSize = 8;

    BVHAccel() = default;

    void buildFromScene(const Scene &scene) {
        // 扁平化所有 TriangleMeshObject 到 tris
        tris.clear();
        triIndices.clear();
        nodes.clear();

        for (const auto &obj_ptr : scene.objects) {
            auto *mesh = dynamic_cast<TriangleMeshObject *>(obj_ptr.get());
            if (!mesh)
                continue;
            AABB bbox;
            for (const auto &v : mesh->vertices) {
                bbox.expand(v.position);
            }
            glm::vec3 center = bbox.center();
            glm::vec3 size = bbox.max - bbox.min;

            // iterate triangles
            for (const auto &tri : mesh->triangles) {
                TriRecord r;
                r.v0 = mesh->vertices[tri.v0].position;
                r.v1 = mesh->vertices[tri.v1].position;
                r.v2 = mesh->vertices[tri.v2].position;
                r.n0 = mesh->vertices[tri.v0].normal;
                r.n1 = mesh->vertices[tri.v1].normal;
                r.n2 = mesh->vertices[tri.v2].normal;
                r.uv0 = mesh->vertices[tri.v0].texCoord;
                r.uv1 = mesh->vertices[tri.v1].texCoord;
                r.uv2 = mesh->vertices[tri.v2].texCoord;
                r.material = &mesh->material; // 注意：mesh 的 material 必须存在且在 scene 生命周期内
                r.centroid = (r.v0 + r.v1 + r.v2) / 3.0f;
                tris.push_back(std::move(r));
            }
        }

        int n = (int)tris.size();
        if (n == 0)
            return;
        triIndices.resize(n);
        for (int i = 0; i < n; ++i)
            triIndices[i] = i;

        nodes.reserve(2 * n);
        buildRecursive(0, n); // builds nodes and fills nodes vector
    }

    // 返回节点索引
    int buildRecursive(int start, int end) {
        int nodeIdx = (int)nodes.size();
        nodes.emplace_back();
        BVHNode &node = nodes.back();

        // compute bounds of this set
        AABB bounds;
        AABB centroidBounds;
        for (int i = start; i < end; ++i) {
            const TriRecord &tr = tris[triIndices[i]];
            bounds.expand(tr.v0);
            bounds.expand(tr.v1);
            bounds.expand(tr.v2);
            centroidBounds.expand(tr.centroid);
        }
        node.bounds = bounds;
        int nTris = end - start;

        if (nTris <= maxLeafSize) {
            node.start = start;
            node.count = nTris;
            node.left = node.right = -1;
            return nodeIdx;
        } else {
            // split by longest axis of centroid bounds
            int axis = centroidBounds.longestAxis();
            int mid = (start + end) / 2;
            // nth_element partition by centroid coordinate
            std::nth_element(triIndices.begin() + start, triIndices.begin() + mid, triIndices.begin() + end,
                             [&](int a, int b) { return tris[a].centroid[axis] < tris[b].centroid[axis]; });
            // if partition degenerates (all centroids equal) -> make leaf
            if (mid == start || mid == end) {
                node.start = start;
                node.count = nTris;
                node.left = node.right = -1;
                return nodeIdx;
            }
            // create children
            int leftChild = buildRecursive(start, mid);
            int rightChild = buildRecursive(mid, end);
            node.left = leftChild;
            node.right = rightChild;
            node.start = 0;
            node.count = 0;
            return nodeIdx;
        }
    }

    // ray-triangle Möller–Trumbore
    static bool moller_trumbore(const glm::vec3 &orig, const glm::vec3 &dir, const glm::vec3 &v0, const glm::vec3 &v1,
                                const glm::vec3 &v2, float &t, float &u, float &v) {
        const float EPS = 1e-8f;
        glm::vec3 edge1 = v1 - v0;
        glm::vec3 edge2 = v2 - v0;
        glm::vec3 pvec = glm::cross(dir, edge2);
        float det = glm::dot(edge1, pvec);
        if (det > -EPS && det < EPS)
            return false;
        float invDet = 1.0f / det;
        glm::vec3 tvec = orig - v0;
        u = glm::dot(tvec, pvec) * invDet;
        if (u < 0.0f || u > 1.0f)
            return false;
        glm::vec3 qvec = glm::cross(tvec, edge1);
        v = glm::dot(dir, qvec) * invDet;
        if (v < 0.0f || u + v > 1.0f)
            return false;
        t = glm::dot(edge2, qvec) * invDet;
        if (t <= EPS)
            return false;
        return true;
    }

    // BVH traversal: find nearest hit; returns whether hit, and fills hit data
    bool traverse(const glm::vec3 &orig, const glm::vec3 &dir, float &outT, glm::vec3 &outHitPoint,
                  glm::vec3 &outNormal, glm::vec2 &outST, Material *&outMat, const Scene &scene) const {
        outT = kInfinity;
        bool hitSomething = false;
        if (nodes.empty()) { // no tris
            return false;
        }

        // Precompute for AABB test
        glm::vec3 invDir(1.0f / dir.x, 1.0f / dir.y, 1.0f / dir.z);
        int dirIsNeg[3] = {invDir.x < 0, invDir.y < 0, invDir.z < 0};

        std::stack<int> st;
        st.push(0); // root

        while (!st.empty()) {
            int ni = st.top();
            st.pop();
            const BVHNode &node = nodes[ni];
            if (!intersectAABB(node.bounds, orig, invDir, dirIsNeg))
                continue;

            if (node.isLeaf()) {
                for (int i = 0; i < node.count; ++i) {
                    int tidx = triIndices[node.start + i];
                    const TriRecord &tri = tris[tidx];
                    float t, u, v;
                    if (moller_trumbore(orig, dir, tri.v0, tri.v1, tri.v2, t, u, v)) {
                        if (t < outT) {
                            outT = t;
                            outHitPoint = orig + dir * t;
                            // interp normal
                            outNormal = glm::normalize((1 - u - v) * tri.n0 + u * tri.n1 + v * tri.n2);
                            outST = (1 - u - v) * tri.uv0 + u * tri.uv1 + v * tri.uv2;
                            outMat = tri.material;
                            hitSomething = true;
                        }
                    }
                }
            } else {
                // push children (order doesn't matter here)
                if (node.left != -1)
                    st.push(node.left);
                if (node.right != -1)
                    st.push(node.right);
            }
        }
        return hitSomething;
    }
};

/* ---------------------------
   全局/静态 BVH 实例（可在 render 前构建）
   --------------------------- */
static BVHAccel g_bvh;

/* ---------------------------
   若 scene 对象内有 SphereObject，保留其原有 intersect 支持。
   流程：先尝试 BVH（三角形），再尝试场景里的 SphereObject（或相反）。
   为兼容性：我们先检查 BVH(三角形) 再独立测试 scene.objects 中实现 intersect 的对象（如 Sphere）。
   --------------------------- */

static std::optional<std::tuple<float, glm::vec3, glm::vec3, glm::vec2, Material *>>
traceBVHAndSpheres(const glm::vec3 &orig, const glm::vec3 &dir, const Scene &scene) {
    float nearestT = kInfinity;
    glm::vec3 hitPoint, normal;
    glm::vec2 st;
    Material *mat = nullptr;

    // 1) BVH 三角形遍历（如果已建）
    float tTri;
    glm::vec3 hpTri, nTri;
    glm::vec2 stTri;
    Material *matTri = nullptr;
    if (!g_bvh.nodes.empty()) {
        if (g_bvh.traverse(orig, dir, tTri, hpTri, nTri, stTri, matTri, scene)) {
            if (tTri < nearestT) {
                nearestT = tTri;
                hitPoint = hpTri;
                normal = nTri;
                st = stTri;
                mat = matTri;
            }
        }
    }

    // 2) 针对 scene.objects 中实现 intersect 的（如 SphereObject），逐个测试并取最小
    for (const auto &obj_ptr : scene.objects) {
        // try object's intersect()
        Object::Intersection inter;
        bool ok = false;
        try {
            ok = obj_ptr->intersect(orig, dir, inter);
        } catch (...) {
            ok = false;
        }
        if (ok && inter.t > 0 && inter.t < nearestT) {
            // ask object for surface properties (if implemented)
            glm::vec3 N;
            glm::vec2 s;
            try {
                obj_ptr->querySurfaceProperties(orig + dir * inter.t, inter, N, s);
            material_guard:
                nearestT = inter.t;
                hitPoint = orig + dir * inter.t;
                normal = N;
                st = s;
                mat = &obj_ptr->material;
            } catch (...) {
                // if querySurfaceProperties not implemented, try fallback: compute normal from intersection (some
                // objects provide inter.normal)
                nearestT = inter.t;
                hitPoint = orig + dir * inter.t;
                normal = glm::vec3(0.0f, 1.0f, 0.0f);
                st = glm::vec2(0.0f);
                mat = &obj_ptr->material;
            }
        }
    }

    if (mat == nullptr)
        return std::nullopt;
    return std::make_optional(std::make_tuple(nearestT, hitPoint, normal, st, mat));
}

/* ---------------------------
   castRay: 递归光线追踪（与之前逻辑一致，但使用 BVH）
   --------------------------- */
glm::vec3 castRayBVH(const glm::vec3 &orig, const glm::vec3 &dir, const Scene &scene, int depth) {
    if (depth > scene.maxDepth)
        return glm::vec3(0.0f);

    auto hitOpt = traceBVHAndSpheres(orig, dir, scene);
    if (!hitOpt)
        return scene.backgroundColor;

    float t;
    glm::vec3 hitPoint, N;
    glm::vec2 st;
    Material *mat;
    std::tie(t, hitPoint, N, st, mat) = *hitOpt;

    glm::vec3 hitColor(0.0f);
    switch (mat->type) {
    case MaterialType::ReflectiveAndRefractive: {
        glm::vec3 reflDir = glm::normalize(glm::reflect(dir, N));
        glm::vec3 refrDir = glm::normalize(refract1(dir, N, mat->ior));
        glm::vec3 reflOrig = (glm::dot(reflDir, N) < 0) ? hitPoint - N * scene.epsilon : hitPoint + N * scene.epsilon;
        glm::vec3 refrOrig = (glm::dot(refrDir, N) < 0) ? hitPoint - N * scene.epsilon : hitPoint + N * scene.epsilon;
        glm::vec3 reflCol = castRayBVH(reflOrig, reflDir, scene, depth + 1);
        glm::vec3 refrCol = castRayBVH(refrOrig, refrDir, scene, depth + 1);
        float kr = fresnel(dir, N, mat->ior);
        hitColor = reflCol * kr + refrCol * (1 - kr);
        break;
    }
    case MaterialType::Reflective: {
        float kr = fresnel(dir, N, mat->ior);
        glm::vec3 reflDir = glm::reflect(dir, N);
        glm::vec3 reflOrig = (glm::dot(reflDir, N) < 0) ? hitPoint + N * scene.epsilon : hitPoint - N * scene.epsilon;
        hitColor = castRayBVH(reflOrig, reflDir, scene, depth + 1) * kr;
        break;
    }
    default: {
        glm::vec3 lightAmt(0.0f), specular(0.0f);
        // 在阴影测试部分修改为：
        const float SHADOW_BIAS = 1e-3f;

        for (const auto &light : scene.lights) {
            glm::vec3 lightDir = light->position - hitPoint;
            float lightDistance = glm::length(lightDir);
            lightDir = glm::normalize(lightDir);
            float LdotN = std::max(0.0f, glm::dot(lightDir, N));

            // 使用更安全的阴影起点
            glm::vec3 shadowOrig = hitPoint + N * SHADOW_BIAS;

            auto shadowHit = traceBVHAndSpheres(shadowOrig, lightDir, scene);
            bool inShadow = false;

            if (shadowHit) {
                float shadowT = std::get<0>(*shadowHit);
                // 确保阴影交点在实际光源距离之前，且有一定距离避免自相交
                if (shadowT > SHADOW_BIAS && shadowT < lightDistance - SHADOW_BIAS) {
                    inShadow = true;
                }
            }

            if (!inShadow) {
                lightAmt += light->intensity * LdotN;
                glm::vec3 reflDir = glm::reflect(-lightDir, N);
                specular += powf(std::max(0.f, glm::dot(reflDir, -dir)), mat->shininess) * light->intensity;
            }
        }
        glm::vec3 diffuseColor = mat->evaluateDiffuseColor(st);
        hitColor = lightAmt * diffuseColor * mat->Kd + specular * mat->Ks;
        break;
    }
    }
    return hitColor;
}

/* ---------------------------
   RayTracingRenderer::render
   - build BVH once per render call
   - then iterate像素 casting rays using castRayBVH
   --------------------------- */
void RayTracingRenderer::render(const Scene &scene, const Camera &camera, float fovY, Texture &framebuffer) {
    // Build BVH from scene (flatten triangles)
    g_bvh.buildFromScene(scene);
    // (Note: You can avoid rebuilding if scene unchanged by caching BVH externally.)

    float scale = std::tan(fovY * 0.5f);
    float imageAspectRatio = static_cast<float>(framebuffer.width) / static_cast<float>(framebuffer.height);

    glm::vec3 forward = glm::normalize(camera.viewDirection);
    glm::vec3 right = glm::normalize(glm::cross(forward, camera.up));
    glm::vec3 up = glm::normalize(glm::cross(right, forward));

    int m = 0;
    for (int j = 0; j < framebuffer.height; ++j) {
        for (int i = 0; i < framebuffer.width; ++i) {
            float px = (2 * ((i + 0.5f) / (float)framebuffer.width) - 1) * imageAspectRatio * scale;
            float py = (1 - 2 * ((j + 0.5f) / (float)framebuffer.height)) * scale;
            glm::vec3 dir = glm::normalize(px * right + py * up + forward);

            glm::vec3 color = castRayBVH(camera.position, dir, scene, 0);

            framebuffer.data[m + 0] = color.x;
            framebuffer.data[m + 1] = color.y;
            framebuffer.data[m + 2] = color.z;
            framebuffer.data[m + 3] = 1.0f;
            m += 4;
        }
        if ((j % 8) == 0) {
            printf("Rendering Progress: %.2f%%\r", 100.0f * (j + 1) / (float)framebuffer.height);
            fflush(stdout);
        }
    }
    printf("\n");
}
