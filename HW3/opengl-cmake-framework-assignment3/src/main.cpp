#include <glad/glad.h>
// Include glad before glfw
#include <GLFW/glfw3.h>

#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include "camera.hpp"
#include "image.hpp"
#include "object.hpp"
#include "rt_renderer.hpp"
#include "shader.hpp"

// We use cmrc to embed assets into the binary
#include <cmrc/cmrc.hpp>
CMRC_DECLARE(resources);

#include <algorithm>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

constexpr char vertexShaderSource[] = R"(
#version 410 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aNormal;
layout (location = 2) in vec2 aTexCoord;

uniform mat4 model;
uniform mat4 view;
uniform mat4 projection;

out vec3 vNormal;
out vec2 TexCoord;
out vec3 vFragPos; // 新增

void main()
{
    gl_Position = projection * view * model * vec4(aPos, 1.0);
    vNormal = mat3(transpose(inverse(model))) * aNormal; // 法线变换
    TexCoord = aTexCoord;
    vFragPos = vec3(model * vec4(aPos, 1.0)); // 传递世界坐标
}
)";

constexpr char fragmentShaderSource[] = R"(
#version 410 core
out vec4 FragColor;

in vec3 vNormal;
in vec2 TexCoord;
in vec3 vFragPos; // 新增

uniform sampler2D diffuse;
uniform mat4 model;
uniform mat4 view;
uniform mat4 projection;

uniform float alpha;

// 光源参数
uniform vec3 lightPos;
uniform vec3 lightColor;
uniform vec3 viewPos;

void main()
{
    vec4 texColor = texture(diffuse, TexCoord);

    // Phong光照
    vec3 norm = normalize(vNormal);
    vec3 fragPos = vFragPos;
    vec3 lightDir = normalize(lightPos - fragPos);
    float diff = max(dot(norm, lightDir), 0.0);

    // 视线方向
    vec3 viewDir = normalize(viewPos - fragPos);
    // 反射方向
    vec3 reflectDir = reflect(-lightDir, norm);
    // 高光
    float spec = pow(max(dot(viewDir, reflectDir), 0.0), 32.0);

    // 衰减
    float distance = length(lightPos - fragPos);
    float attenuation = 1.0 / (1.0 + 0.01 * distance + 0.001 * distance * distance);

    vec3 ambient = 0.5 * texColor.rgb;
    vec3 diffuse = diff * texColor.rgb * lightColor;
    vec3 specular = spec * lightColor;

    vec3 result = (ambient + diffuse + specular) * attenuation;
    FragColor = vec4(result, alpha * texColor.a);
}
)";

GLuint createGlTexture(const Texture &t) {
    GLuint texture;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    // set the texture wrapping parameters
    // set texture wrapping to GL_REPEAT (default wrapping method)
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S,
                    t.wrapS == Texture::WrapMode::Repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T,
                    t.wrapT == Texture::WrapMode::Repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    // set texture filtering parameters
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    // load image, create texture and generate mipmaps
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, t.width, t.height, 0, GL_RGBA, GL_FLOAT, t.data.data());
    glGenerateMipmap(GL_TEXTURE_2D);
    return texture;
}

struct GlObjectWrapper {
    GLuint vao{}, vbo{}, ebo{};
    GLsizei indexCount{};
};

GlObjectWrapper createGlObject(const TriangleMeshObject &obj) {
    GlObjectWrapper glObj;
    glGenVertexArrays(1, &glObj.vao);
    glGenBuffers(1, &glObj.vbo);
    glGenBuffers(1, &glObj.ebo);

    std::vector<float> attributes;
    for (const auto &vertex : obj.vertices) {
        attributes.push_back(vertex.position.x);
        attributes.push_back(vertex.position.y);
        attributes.push_back(vertex.position.z);
        attributes.push_back(vertex.normal.x);
        attributes.push_back(vertex.normal.y);
        attributes.push_back(vertex.normal.z);
        attributes.push_back(vertex.texCoord.x);
        attributes.push_back(vertex.texCoord.y);
    }
    std::vector<unsigned int> indices;
    for (const auto &tri : obj.triangles) {
        indices.push_back(tri.v0);
        indices.push_back(tri.v1);
        indices.push_back(tri.v2);
    }
    glObj.indexCount = static_cast<GLsizei>(indices.size());
    glBindVertexArray(glObj.vao);
    glBindBuffer(GL_ARRAY_BUFFER, glObj.vbo);
    glBufferData(GL_ARRAY_BUFFER, attributes.size() * sizeof(float), attributes.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, glObj.ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(unsigned int), indices.data(), GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void *)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void *)(3 * sizeof(float)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void *)(6 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glBindVertexArray(0);                     // unbind VAO
    glBindBuffer(GL_ARRAY_BUFFER, 0);         // unbind VBO
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0); // unbind EBO
    return glObj;
}

// 加载 OBJ 文件并创建 TriangleMeshObject
TriangleMeshObject loadObjFile(const std::string &objContent, Material &&material) {
    std::vector<glm::vec3> positions;
    std::vector<glm::vec3> normals;
    std::vector<glm::vec2> texCoords;
    std::vector<TriangleMeshObject::Vertex> vertices;
    std::vector<TriangleMeshObject::Triangle> triangles;

    std::istringstream iss(objContent);
    std::string line;

    while (std::getline(iss, line)) {
        if (line.empty() || line[0] == '#')
            continue;

        std::istringstream lineStream(line);
        std::string type;
        lineStream >> type;

        if (type == "v") {
            // 顶点位置
            float x, y, z;
            lineStream >> x >> y >> z;
            positions.push_back(glm::vec3(x, y, z));
        } else if (type == "vt") {
            // 纹理坐标
            float u, v;
            lineStream >> u >> v;
            texCoords.push_back(glm::vec2(u, 1.0f - v));
        } else if (type == "vn") {
            // 法线
            float x, y, z;
            lineStream >> x >> y >> z;
            normals.push_back(glm::normalize(glm::vec3(x, y, z)));
        } else if (type == "f") {
            // 面（可能包含顶点/纹理/法线索引）
            std::vector<std::string> faceIndices;
            std::string faceIndex;
            while (lineStream >> faceIndex) {
                faceIndices.push_back(faceIndex);
            }

            // 解析每个面的索引（格式：v/vt/vn 或 v//vn 或 v/vt）
            auto parseFaceIndex = [](const std::string &indexStr, int &v, int &vt, int &vn) {
                v = vt = vn = 0;
                std::istringstream idxStream(indexStr);
                std::string token;
                int part = 0;
                while (std::getline(idxStream, token, '/')) {
                    if (!token.empty()) {
                        int val = std::stoi(token);
                        if (part == 0)
                            v = val;
                        else if (part == 1)
                            vt = val;
                        else if (part == 2)
                            vn = val;
                    }
                    part++;
                }
            };

            // 将面转换为三角形（支持三角形和四边形）
            if (faceIndices.size() >= 3) {
                int v0, vt0, vn0;
                parseFaceIndex(faceIndices[0], v0, vt0, vn0);

                for (size_t i = 1; i < faceIndices.size() - 1; i++) {
                    int v1, vt1, vn1;
                    int v2, vt2, vn2;
                    parseFaceIndex(faceIndices[i], v1, vt1, vn1);
                    parseFaceIndex(faceIndices[i + 1], v2, vt2, vn2);

                    // OBJ 使用 1-based 索引，转换为 0-based
                    TriangleMeshObject::Vertex vert0, vert1, vert2;

                    if (v0 > 0 && v0 <= static_cast<int>(positions.size())) {
                        vert0.position = positions[v0 - 1];
                    }
                    if (vt0 > 0 && vt0 <= static_cast<int>(texCoords.size())) {
                        vert0.texCoord = texCoords[vt0 - 1];
                    }
                    if (vn0 > 0 && vn0 <= static_cast<int>(normals.size())) {
                        vert0.normal = normals[vn0 - 1];
                    }

                    if (v1 > 0 && v1 <= static_cast<int>(positions.size())) {
                        vert1.position = positions[v1 - 1];
                    }
                    if (vt1 > 0 && vt1 <= static_cast<int>(texCoords.size())) {
                        vert1.texCoord = texCoords[vt1 - 1];
                    }
                    if (vn1 > 0 && vn1 <= static_cast<int>(normals.size())) {
                        vert1.normal = normals[vn1 - 1];
                    }

                    if (v2 > 0 && v2 <= static_cast<int>(positions.size())) {
                        vert2.position = positions[v2 - 1];
                    }
                    if (vt2 > 0 && vt2 <= static_cast<int>(texCoords.size())) {
                        vert2.texCoord = texCoords[vt2 - 1];
                    }
                    if (vn2 > 0 && vn2 <= static_cast<int>(normals.size())) {
                        vert2.normal = normals[vn2 - 1];
                    }

                    // 如果没有法线，计算面法线
                    if (vert0.normal == glm::vec3(0.0f) && vert1.normal == glm::vec3(0.0f) &&
                        vert2.normal == glm::vec3(0.0f)) {
                        glm::vec3 edge1 = vert1.position - vert0.position;
                        glm::vec3 edge2 = vert2.position - vert0.position;
                        glm::vec3 faceNormal = glm::normalize(glm::cross(edge1, edge2));
                        vert0.normal = faceNormal;
                        vert1.normal = faceNormal;
                        vert2.normal = faceNormal;
                    }

                    unsigned int baseIndex = static_cast<unsigned int>(vertices.size());
                    vertices.push_back(vert0);
                    vertices.push_back(vert1);
                    vertices.push_back(vert2);
                    triangles.push_back({baseIndex, baseIndex + 1, baseIndex + 2});
                }
            }
        }
    }

    TriangleMeshObject mesh(std::move(material), vertices, triangles);
    return mesh;
}

GlObjectWrapper createGlObject(const SphereObject &obj, int segments = 36) {
    std::vector<TriangleMeshObject::Vertex> sphere_vertices{};
    std::vector<TriangleMeshObject::Triangle> sphere_triangles{};
    for (int iy = 0; iy <= segments; iy++) {
        float v = static_cast<float>(iy) / static_cast<float>(segments);
        float theta = v * glm::pi<float>();
        for (int ix = 0; ix <= segments; ix++) {
            float u = static_cast<float>(ix) / static_cast<float>(segments);
            float phi = u * 2.0f * glm::pi<float>();

            glm::vec3 position;
            position.x = obj.radius * glm::sin(theta) * glm::cos(phi);
            position.y = obj.radius * glm::sin(theta) * glm::sin(phi);
            position.z = obj.radius * glm::cos(theta);

            glm::vec3 normal = glm::normalize(position);
            glm::vec2 texCoord(u, 1.0f - v);

            sphere_vertices.push_back({position + obj.center, normal, texCoord});
        }
    }
    for (int iy = 0; iy < segments; iy++) {
        for (int ix = 0; ix < segments; ix++) {
            int a = iy * (segments + 1) + (ix + 1);
            int b = iy * (segments + 1) + ix;
            int c = (iy + 1) * (segments + 1) + ix;
            int d = (iy + 1) * (segments + 1) + (ix + 1);
            if (iy != 0) {
                sphere_triangles.push_back(
                    {static_cast<unsigned int>(a), static_cast<unsigned int>(b), static_cast<unsigned int>(d)});
            }
            if (iy != segments - 1) {
                sphere_triangles.push_back(
                    {static_cast<unsigned int>(b), static_cast<unsigned int>(c), static_cast<unsigned int>(d)});
            }
        }
    }
    TriangleMeshObject sphereMeshObj{{}, sphere_vertices, sphere_triangles};
    return createGlObject(sphereMeshObj);
}

struct Application {
    enum class RenderMode { Phong, RayTracing };
    RenderMode renderMode = RenderMode::Phong;
    GLFWwindow *window = nullptr;
    int framebufferWidth = 800;
    int framebufferHeight = 600;

    // Scene setup variables can go here
    Shader shader{};
    GlObjectWrapper cubeVAO{}, floorVAO{}, sphereVAO{}, penguinVAO{}, teapotVAO{}, wallVAO{};
    GLuint textureBoxGl{}, textureFloorGl{}, texturePenguinGl{}, textureWhiteGl{}, textureYellowGl{};
    enum class CameraMode : int { Perspective, Orthographic } cameraMode;
    Camera camera{};
    // Objects for ray tracing
    Scene scene{};

    GLuint rayTracingResultTexture{};

    // 在 Application 里新增一个方法：用于绘制基于 OpenGL 的实时预览（把原 Phong 绘制代码搬到这里）
    void drawRasterScene() {
        shader.use();
        {
            // bind textures on corresponding texture units
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, textureBoxGl);
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, textureFloorGl);

            // compute uniform mats
            glm::mat4 modelMatrix = glm::mat4(1.0f); // identity
            glm::mat4 viewMatrix = camera.view();
            glm::mat4 projectionMatrix;
            float aspect = static_cast<float>(framebufferWidth) / static_cast<float>(framebufferHeight);
            if (cameraMode == CameraMode::Perspective) {
                projectionMatrix = glm::perspective(glm::radians(45.0f), aspect, 0.01f, 50.0f);
            } else {
                float orthoHeight = 2.0f;
                float orthoWidth = orthoHeight * aspect;
                projectionMatrix = glm::ortho(-orthoWidth, orthoWidth, -orthoHeight, orthoHeight, 0.01f, 50.0f);
            }

            // 必要的光照与视点 uniform（与你 sceneSetup 使用的一致）
            shader.setVec3("lightPos", glm::vec3(0.0f, 5.0f, 1.5f)); // 墙壁中央
            shader.setVec3("lightColor", glm::vec3(3.0f, 3.0f, 3.0f));
            shader.setVec3("viewPos", camera.position);

            // draw the floor
            glBindVertexArray(floorVAO.vao);
            shader.setMat4("model", modelMatrix);
            shader.setMat4("view", viewMatrix);
            shader.setMat4("projection", projectionMatrix);
            shader.setInt("diffuse", 1);
            shader.setFloat("alpha", 1.0f); // 不透明
            glDrawElements(GL_TRIANGLES, floorVAO.indexCount, GL_UNSIGNED_INT, 0);
            glBindVertexArray(0);

            // draw the yellow wall
            glBindVertexArray(wallVAO.vao);
            glm::mat4 wallModel = glm::mat4(1.0f);
            shader.setMat4("model", wallModel);
            shader.setMat4("view", viewMatrix);
            shader.setMat4("projection", projectionMatrix);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, textureYellowGl);
            shader.setInt("diffuse", 0);
            shader.setFloat("alpha", 1.0f); // 不透明
            glDrawElements(GL_TRIANGLES, wallVAO.indexCount, GL_UNSIGNED_INT, 0);
            glBindVertexArray(0);

            // 绘制企鹅模型
            glBindVertexArray(penguinVAO.vao);
            glm::mat4 penguinModel = glm::mat4(1.0f); // 缩放
            shader.setMat4("model", penguinModel);
            shader.setMat4("view", viewMatrix);
            shader.setMat4("projection", projectionMatrix);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, texturePenguinGl);
            shader.setInt("diffuse", 0);
            shader.setFloat("alpha", 1.0f); // 不透明
            glDrawElements(GL_TRIANGLES, penguinVAO.indexCount, GL_UNSIGNED_INT, 0);
            glBindVertexArray(0);

            // 绘制透明茶壶（最后绘制，确保正确的透明度混合）
            glDepthMask(GL_FALSE);
            glBindVertexArray(teapotVAO.vao);
            glm::mat4 teapotModel = glm::mat4(1.0f); // 不再做变换                                 // 缩放
            shader.setMat4("model", teapotModel);
            shader.setMat4("view", viewMatrix);
            shader.setMat4("projection", projectionMatrix);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, textureWhiteGl);
            shader.setInt("diffuse", 0);
            shader.setFloat("alpha", 0.5f); // 半透明
            glDrawElements(GL_TRIANGLES, teapotVAO.indexCount, GL_UNSIGNED_INT, 0);
            glBindVertexArray(0);
            glDepthMask(GL_TRUE); // 重新启用深度写入

            // （如果你还有 cube 等可见物件，也在这里绘制）
        }
        shader.release();
    }

    /// @brief GLFW error callback
    /// @param error The error code
    /// @param description A description of the error
    static void errorCallback(int error, const char *description) {
        std::cerr << "GLFW error " << error << ": " << description << std::endl;
    }

    /// @brief Callback function for framebuffer size changes
    /// @param window The GLFW window
    /// @param width The new width of the framebuffer
    /// @param height The new height of the framebuffer
    static void framebufferSizeCallback(GLFWwindow *window, int width, int height) {
        // We use glfwGetWindowUserPointer to get the Application instance
        // The instance is set in the initialize() method via glfwSetWindowUserPointer(window, this)
        Application *app = static_cast<Application *>(glfwGetWindowUserPointer(window));
        app->framebufferWidth = width;
        app->framebufferHeight = height;
        glViewport(0, 0, width, height);
    }

    static void scrollCallback(GLFWwindow *window, double xoffset, double yoffset) {
        Application *app = static_cast<Application *>(glfwGetWindowUserPointer(window));
        // Move the camera along its view direction
        glm::vec3 direction = glm::normalize(app->camera.viewDirection);
        app->camera.position += static_cast<float>(yoffset) * 0.5f * direction;
    }

    /// @brief Initialize the window
    /// @return True if initialization was successful, false otherwise
    bool initialize() {
        if (!glfwInit()) {
            std::cerr << "Unable to initialize GLFW" << std::endl;
            return false;
        }
        glfwSetErrorCallback(errorCallback);

        // NOTE: We set the OpenGL version to 4.1 core profile here
        // macOS supports up to OpenGL 4.1
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
        // This is to make MacOS happy; should not be needed
        glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif
        glfwWindowHint(GLFW_RESIZABLE, GL_TRUE); // Allow resizing

        window = glfwCreateWindow(framebufferWidth, framebufferHeight, "OpenGL Demo", nullptr, nullptr);
        if (!window) {
            std::cerr << "Unable to create GLFW window" << std::endl;
            glfwTerminate();
            return false;
        }

        // Set current OpenGL context
        glfwMakeContextCurrent(window);

        // Set the required callback functions
        glfwSetWindowUserPointer(window, this);
        glfwSetFramebufferSizeCallback(window, framebufferSizeCallback);
        glfwSetScrollCallback(window, scrollCallback);

        // Load OpenGL function pointers with GLAD
        int gladInitRes = gladLoadGL();
        if (!gladInitRes) {
            std::cerr << "Unable to initialize GLAD" << std::endl;
            glfwDestroyWindow(window);
            glfwTerminate();
            return false;
        }

        // Define the viewport dimensions
        glfwGetFramebufferSize(window, &framebufferWidth, &framebufferHeight);
        glViewport(0, 0, framebufferWidth, framebufferHeight);

        int glfwInitRes = glfwInit();
        if (!glfwInitRes) {
            std::cerr << "Unable to initialize GLFW" << std::endl;
            return false;
        }

        // Initialize ImGui
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO &io = ImGui::GetIO();
        io.IniFilename = nullptr; // disable save ini file
        io.LogFilename = nullptr; // disable log file

        ImGui::StyleColorsDark();
        ImGui_ImplGlfw_InitForOpenGL(window, true);
        ImGui_ImplOpenGL3_Init("#version 330");
        return true;
    }

    bool sceneSetup() {
        shader.loadSource(std::string_view(vertexShaderSource), std::string_view(fragmentShaderSource));

        glEnable(GL_DEPTH_TEST);
        glClearDepth(1.0f);

        // 启用混合以支持透明度
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

        // camera
        cameraMode = CameraMode::Perspective;
        camera.up = glm::vec3(0.0f, 0.0f, 1.0f);
        camera.position = glm::vec3(0.0f, -5.0f, 0.0f);
        camera.viewDirection = glm::vec3(0.0f, 1.0f, 0.0f);

        // clang-format off
        // Cube vertices
        std::vector<TriangleMeshObject::Vertex> cube_vertices{
             // positions           // normals             // texture coords
            {{-0.5f, -0.5f, -0.5f}, { 0.0f,  0.0f, -1.0f}, {0.0f, 0.0f}},
            {{ 0.5f, -0.5f, -0.5f}, { 0.0f,  0.0f, -1.0f}, {1.0f, 0.0f}},
            {{ 0.5f,  0.5f, -0.5f}, { 0.0f,  0.0f, -1.0f}, {1.0f, 1.0f}},
            {{-0.5f,  0.5f, -0.5f}, { 0.0f,  0.0f, -1.0f}, {0.0f, 1.0f}},

            {{-0.5f, -0.5f,  0.5f}, { 0.0f,  0.0f,  1.0f}, {0.0f, 0.0f}},
            {{ 0.5f, -0.5f,  0.5f}, { 0.0f,  0.0f,  1.0f}, {1.0f, 0.0f}},
            {{ 0.5f,  0.5f,  0.5f}, { 0.0f,  0.0f,  1.0f}, {1.0f, 1.0f}},
            {{-0.5f,  0.5f,  0.5f}, { 0.0f,  0.0f,  1.0f}, {0.0f, 1.0f}},

            {{-0.5f,  0.5f,  0.5f}, {-1.0f,  0.0f,  0.0f}, {1.0f, 0.0f}},
            {{-0.5f,  0.5f, -0.5f}, {-1.0f,  0.0f,  0.0f}, {1.0f, 1.0f}},
            {{-0.5f, -0.5f, -0.5f}, {-1.0f,  0.0f,  0.0f}, {0.0f, 1.0f}},
            {{-0.5f, -0.5f,  0.5f}, {-1.0f,  0.0f,  0.0f}, {0.0f, 0.0f}},

            {{ 0.5f,  0.5f,  0.5f}, { 1.0f,  0.0f,  0.0f}, {1.0f, 0.0f}},
            {{ 0.5f,  0.5f, -0.5f}, { 1.0f,  0.0f,  0.0f}, {1.0f, 1.0f}},
            {{ 0.5f, -0.5f, -0.5f}, { 1.0f,  0.0f,  0.0f}, {0.0f, 1.0f}},
            {{ 0.5f, -0.5f,  0.5f}, { 1.0f,  0.0f,  0.0f}, {0.0f, 0.0f}},

            {{-0.5f, -0.5f, -0.5f}, { 0.0f, -1.0f,  0.0f}, {0.0f, 1.0f}},
            {{ 0.5f, -0.5f, -0.5f}, { 0.0f, -1.0f,  0.0f}, {1.0f, 1.0f}},
            {{ 0.5f, -0.5f,  0.5f}, { 0.0f, -1.0f,  0.0f}, {1.0f, 0.0f}},
            {{-0.5f, -0.5f,  0.5f}, { 0.0f, -1.0f,  0.0f}, {0.0f, 0.0f}},

            {{-0.5f,  0.5f, -0.5f}, { 0.0f,  1.0f,  0.0f}, {0.0f, 1.0f}},
            {{ 0.5f,  0.5f, -0.5f}, { 0.0f,  1.0f,  0.0f}, {1.0f, 1.0f}},
            {{ 0.5f,  0.5f,  0.5f}, { 0.0f,  1.0f,  0.0f}, {1.0f, 0.0f}},
            {{-0.5f,  0.5f,  0.5f}, { 0.0f,  1.0f,  0.0f}, {0.0f, 0.0f}},
        };
        std::vector<TriangleMeshObject::Triangle> cube_triangles{
            { 0,  1,  2}, { 2,  3,  0},
            { 4,  5,  6}, { 6,  7,  4},
            { 8,  9, 10}, {10, 11,  8},
            {12, 13, 14}, {14, 15, 12},
            {16, 17, 18}, {18, 19, 16},
            {20, 21, 22}, {22, 23, 20},
        };
        // clang-format on
        // scene.objects.push_back(std::make_unique<TriangleMeshObject>(Material{}, cube_vertices, cube_triangles));
        // auto *cubeObj = static_cast<TriangleMeshObject *>(scene.objects.back().get());
        // cubeVAO = createGlObject(*cubeObj);

        // clang-format off
        Material floorMaterial{};
        floorMaterial.type = MaterialType::Reflective; // 镜面反射
        std::vector<TriangleMeshObject::Vertex> floor_vertices{
            {{-5.0f, -5.0f, -1.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}},
            {{ 5.0f, -5.0f, -1.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f}},
            {{ 5.0f,  5.0f, -1.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f}},
            {{-5.0f,  5.0f, -1.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f}},
        };
        std::vector<TriangleMeshObject::Triangle> floor_triangles{
            {0, 1, 2}, {2, 3, 0},
        };
        // clang-format on
        scene.objects.push_back(std::make_unique<TriangleMeshObject>(Material{}, floor_vertices, floor_triangles));
        auto *floorObj = static_cast<TriangleMeshObject *>(scene.objects.back().get());
        floorVAO = createGlObject(*floorObj);

        // add a ball
        // We can use TriangleMeshObject to represent sphere for ray tracing.
        // We use SphereObject because its implementation is provided so that you can check if you implemented
        // ray tracing correctly.
        // scene.objects.push_back(std::make_unique<SphereObject>(Material{MaterialType::ReflectiveAndRefractive},
        // glm::vec3{0.3f, -2.0f, 0.0f}, 0.5f));
        // auto *sphereObj = static_cast<SphereObject *>(scene.objects.back().get());
        // sphereObj->material.ior = 1.5f;
        // sphereVAO = createGlObject(*sphereObj);

        // texture 1
        // ---------
        // cmrc::embedded_filesystem fs = cmrc::resources::get_filesystem();
        // auto file1 = fs.open("resources/container.jpg");
        // Texture t1;
        // if (!t1.loadFromMemory(file1.begin(), file1.size())) {
        //     std::cerr << "Failed to create texture1 from image data" << std::endl;
        //     return false;
        // }
        // textureBoxGl = createGlTexture(t1);
        // cubeObj->material.diffuseTexture = std::make_unique<Texture>(t1);

        cmrc::embedded_filesystem fs = cmrc::resources::get_filesystem();
        // texture floor
        // ---------
        auto file2 = fs.open("resources/floor_diffuse.tga");
        Texture t2;
        if (!t2.loadFromMemory(file2.begin(), file2.size())) {
            std::cerr << "Failed to create texture2 from image data" << std::endl;
            return false;
        }
        textureFloorGl = createGlTexture(t2);
        floorObj->material.diffuseTexture = std::make_unique<Texture>(t2);

        // texture penguin
        // ---------
        auto objFile = fs.open("resources/textured/PenguinBaseMesh.obj");
        std::string objContent(objFile.begin(), objFile.end());

        // 加载企鹅纹理
        auto penguinTexFile = fs.open("resources/textured/Penguin_Diffuse_Color.png");
        Texture tPenguin;
        if (!tPenguin.loadFromMemory(penguinTexFile.begin(), penguinTexFile.size())) {
            std::cerr << "Failed to create penguin texture from image data" << std::endl;
            return false;
        }
        texturePenguinGl = createGlTexture(tPenguin);

        Material penguinMaterial{};
        penguinMaterial.diffuseTexture = std::make_unique<Texture>(tPenguin);

        // 先加载mesh
        TriangleMeshObject penguinMesh = loadObjFile(objContent, std::move(penguinMaterial));

        // 对 mesh.vertices 做世界变换（和你的OpenGL渲染一致）
        glm::mat4 penguinModel =
            glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, -1.0f))                    // 先移到地面
            * glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), glm::vec3(1.0f, 0.0f, 0.0f)) // 站起来
            * glm::scale(glm::mat4(1.0f), glm::vec3(2.0f));                                  // 缩放
        for (auto &v : penguinMesh.vertices) {
            glm::vec4 pos = penguinModel * glm::vec4(v.position, 1.0f);
            v.position = glm::vec3(pos);
            v.normal = glm::normalize(glm::mat3(glm::transpose(glm::inverse(penguinModel))) * v.normal);
        }

        // 再加入场景
        scene.objects.push_back(std::make_unique<TriangleMeshObject>(std::move(penguinMesh)));
        auto *penguinObj = static_cast<TriangleMeshObject *>(scene.objects.back().get());
        penguinVAO = createGlObject(*penguinObj);

        // 加载透明茶壶模型
        // ---------
        // 加载透明茶壶模型
        auto teapotObjFile = fs.open("resources/transparent/teapot.obj");
        std::string teapotContent(teapotObjFile.begin(), teapotObjFile.end());

        Material teapotMaterial{};
        // 茶壶使用透明材质，创建一个简单的白色纹理
        Texture whiteTexture(1, 1);
        whiteTexture.data[0] = 1.0f;                                 // R
        whiteTexture.data[1] = 1.0f;                                 // G
        whiteTexture.data[2] = 1.0f;                                 // B
        whiteTexture.data[3] = 1.0f;                                 // A
        teapotMaterial.type = MaterialType::ReflectiveAndRefractive; // 关键：设置为透明材质
        teapotMaterial.ior = 1.5f;                                   // 折射率（玻璃一般是1.5）
        teapotMaterial.diffuseTexture = std::make_unique<Texture>(whiteTexture);

        // 先加载mesh
        TriangleMeshObject teapotMesh = loadObjFile(teapotContent, std::move(teapotMaterial));

        // 对 mesh.vertices 做世界变换（和你的OpenGL渲染一致）
        glm::mat4 teapotModel = glm::translate(glm::mat4(1.0f), glm::vec3(2.0f, -1.0f, 0.0f)) *
                                glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), glm::vec3(1.0f, 0.0f, 0.0f)) *
                                glm::scale(glm::mat4(1.0f), glm::vec3(0.05f));
        for (auto &v : teapotMesh.vertices) {
            glm::vec4 pos = teapotModel * glm::vec4(v.position, 1.0f);
            v.position = glm::vec3(pos);
            v.normal = glm::normalize(glm::mat3(glm::transpose(glm::inverse(teapotModel))) * v.normal);
        }

        // 再加入场景
        scene.objects.push_back(std::make_unique<TriangleMeshObject>(std::move(teapotMesh)));
        auto *teapotObj = static_cast<TriangleMeshObject *>(scene.objects.back().get());
        teapotVAO = createGlObject(*teapotObj);

        // 为茶壶创建白色纹理的 OpenGL 纹理对象
        unsigned char whiteTexData[4] = {255, 255, 255, 255};
        glGenTextures(1, &textureWhiteGl);
        glBindTexture(GL_TEXTURE_2D, textureWhiteGl);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, whiteTexData);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glBindTexture(GL_TEXTURE_2D, 0);

        // 添加黄色墙壁
        Material wallMaterial{};
        // 创建一个黄色纹理
        Texture yellowTexture(1, 1);
        yellowTexture.data[0] = 1.0f; // R
        yellowTexture.data[1] = 1.0f; // G
        yellowTexture.data[2] = 0.0f; // B
        yellowTexture.data[3] = 1.0f; // A
        wallMaterial.diffuseTexture = std::make_unique<Texture>(yellowTexture);

        std::vector<TriangleMeshObject::Vertex> wall_vertices{
            {{-5.0f, 5.0f, -1.0f}, {0.0f, -1.0f, 0.0f}, {0.0f, 0.0f}},
            {{5.0f, 5.0f, -1.0f}, {0.0f, -1.0f, 0.0f}, {1.0f, 0.0f}},
            {{5.0f, 5.0f, 4.0f}, {0.0f, -1.0f, 0.0f}, {1.0f, 1.0f}},
            {{-5.0f, 5.0f, 4.0f}, {0.0f, -1.0f, 0.0f}, {0.0f, 1.0f}},
        };
        std::vector<TriangleMeshObject::Triangle> wall_triangles{
            {0, 1, 2},
            {2, 3, 0},
        };
        scene.objects.push_back(
            std::make_unique<TriangleMeshObject>(std::move(wallMaterial), wall_vertices, wall_triangles));
        auto *wallObj = static_cast<TriangleMeshObject *>(scene.objects.back().get());
        wallVAO = createGlObject(*wallObj);

        // 创建黄色纹理的OpenGL对象
        unsigned char yellowTexData[4] = {255, 255, 0, 255};
        glGenTextures(1, &textureYellowGl);
        glBindTexture(GL_TEXTURE_2D, textureYellowGl);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, yellowTexData);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glBindTexture(GL_TEXTURE_2D, 0);

        scene.lights.push_back(std::make_unique<Light>(Light{
            glm::vec3(0.0f, 5.0f, 1.5f), // 墙壁中央
            glm::vec3(1.0f, 1.0f, 1.0f)  // 白色光
        }));

        // tell opengl for each sampler to which texture unit it belongs to (only has to be done once)
        shader.use(); // don't forget to activate/use the shader before setting uniforms!
        shader.setInt("diffuse", 0);
        shader.release();

        scene.backgroundColor = glm::vec3(0.2f, 0.7f, 0.8f);
        scene.lights.push_back(std::make_unique<Light>(Light{glm::vec3(0.0f, -2.0f, 3.0f), glm::vec3(1.0f)}));
        return true;
    }

    double lastTime{};
    double lastX{}, lastY{};
    bool dragging{};
    void control() {
        if (renderMode == RenderMode::RayTracing)
            return;
        // Use WASD keys to move the camera
        if (lastTime == 0.0) {
            lastTime = glfwGetTime();
        }
        double currentTime = glfwGetTime();
        float deltaTime = static_cast<float>(currentTime - lastTime);
        lastTime = currentTime;
        float moveSpeed = 5.0f;
        // We use a first-person style camera control:
        // - WASD to move within the plane perpendicular to the up direction
        // - QE to move along the up direction
        // - mouse drag to look around
        glm::vec3 right = glm::normalize(glm::cross(camera.viewDirection, camera.up));
        glm::vec3 front = glm::normalize(glm::cross(camera.up, right));
        glm::vec3 up = glm::normalize(camera.up);
        if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS) {
            camera.position += moveSpeed * deltaTime * front;
        }
        if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS) {
            camera.position -= moveSpeed * deltaTime * front;
        }
        if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS) {
            camera.position -= right * moveSpeed * deltaTime;
        }
        if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS) {
            camera.position += right * moveSpeed * deltaTime;
        }
        if (glfwGetKey(window, GLFW_KEY_Q) == GLFW_PRESS) {
            camera.position += moveSpeed * deltaTime * up;
        }
        if (glfwGetKey(window, GLFW_KEY_E) == GLFW_PRESS) {
            camera.position -= moveSpeed * deltaTime * up;
        }
        // Use mouse drag to look around
        if (ImGui::GetIO().WantCaptureMouse) {
            // Do not control camera when ImGui wants the mouse
            dragging = false;
        } else if (glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS) {
            double xpos, ypos;
            glfwGetCursorPos(window, &xpos, &ypos);
            if (!dragging) {
                dragging = true;
            } else {
                int windowWidth;
                glfwGetWindowSize(window, &windowWidth, nullptr);
                float xoffset = static_cast<float>(xpos - lastX);
                float yoffset = static_cast<float>(ypos - lastY);
                float sensitivity = 1.0f / static_cast<float>(windowWidth); // change this value to your liking
                xoffset *= sensitivity;
                yoffset *= sensitivity;

                // we transform the view direction to a local frame defined by right, front, and up
                glm::mat3 viewFrame = glm::mat3(right, front, up);
                glm::vec3 viewDirInFrame = glm::inverse(viewFrame) * camera.viewDirection;
                // float yaw = atan2(viewDirInFrame.y, viewDirInFrame.x);
                float yaw = glm::radians(90.0f);
                float pitch = asin(viewDirInFrame.z);

                float newPitch = std::max(glm::radians(-89.0f), std::min(glm::radians(89.0f), pitch - yoffset));
                float newYaw = yaw - xoffset;
                glm::vec3 newViewDirInFrame{
                    cos(newPitch) * cos(newYaw),
                    cos(newPitch) * sin(newYaw),
                    sin(newPitch),
                };
                camera.viewDirection = glm::normalize(viewFrame * newViewDirInFrame);
            }
            lastX = xpos;
            lastY = ypos;
        } else {
            dragging = false;
        }
    }

    bool rayTracingResultWindowOpen = false;
    void run() {
        glClearColor(0.3f, 0.2f, 0.3f, 1.0f);

        // Main render loop
        while (!glfwWindowShouldClose(window)) {
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            if (renderMode == RenderMode::Phong) {
                control();
                drawRasterScene();
            } else {
                // 不运行控制()
                drawRasterScene();
            }

            // Adds a simple ImGui window
            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplGlfw_NewFrame();
            ImGui::NewFrame();
            {
                ImGui::Begin("Dialog");
                ImGui::Text("Frame time: %.3f ms/frame (%.1f FPS)", 1000.0f / ImGui::GetIO().Framerate,
                            ImGui::GetIO().Framerate);
                int renderModeInt = static_cast<int>(renderMode);
                ImGui::RadioButton("Phong", &renderModeInt, static_cast<int>(RenderMode::Phong));
                ImGui::RadioButton("Ray Tracing (Whitted)", &renderModeInt, static_cast<int>(RenderMode::RayTracing));
                renderMode = static_cast<RenderMode>(renderModeInt);
                // TODO You can add more ImGui widgets here, for example:
                // if (ImGui::Button("MyButton")) {
                //     std::cerr << "MyButton clicked!" << std::endl;
                // }
                if (renderMode == RenderMode::RayTracing) {
                    if (ImGui::Button("Trace & Save")) {
                        RayTracingRenderer renderer{};
                        int width = 1024, height = 768; // 高清分辨率
                        Texture renderTarget(width, height);
                        // 固定视角
                        Camera staticCamera;
                        staticCamera.position = glm::vec3(5.0f, -9.0f, 5.0f);
                        staticCamera.viewDirection = glm::normalize(glm::vec3(-0.5f, 1.0f, -0.8f));
                        staticCamera.up = glm::vec3(0.0f, 0.0f, 1.0f);
                        scene.maxDepth = 5;
                        renderer.render(scene, staticCamera, glm::radians(45.0f), renderTarget);
                        Image img = renderTarget.toImage();
                        img.save("render.png");
                        std::cout << "Saved ray tracing result to render.png" << std::endl;
                    }
                    ImGui::Text("The camera is locked in Ray tracing mode and cannot roam.");
                }
                ImGui::End();
                if (rayTracingResultTexture != 0 && rayTracingResultWindowOpen) {
                    float initialWindowWidth = static_cast<float>(framebufferWidth) * 0.4f;
                    float aspect = static_cast<float>(framebufferWidth) / static_cast<float>(framebufferHeight);
                    ImGui::SetNextWindowSize(ImVec2(initialWindowWidth, initialWindowWidth / aspect + 30.0f),
                                             ImGuiCond_Once);
                    if (ImGui::Begin("Ray Tracing Result", &rayTracingResultWindowOpen)) {
                        float width = ImGui::GetWindowWidth();
                        float padding = ImGui::GetStyle().WindowPadding.x;
                        width -= padding * 2;
                        ImGui::Image(reinterpret_cast<void *>(static_cast<intptr_t>(rayTracingResultTexture)),
                                     ImVec2(width, width / aspect));
                    }
                    ImGui::End();
                }
            }
            ImGui::Render();
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

            GLenum err;
            while ((err = glGetError()) != GL_NO_ERROR) {
                std::cerr << "OpenGL error: " << err << std::endl;
            }
            // Exits on ESC key press
            // TODO You can add more input handling here
            if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS) {
                glfwSetWindowShouldClose(window, true);
            }
            glfwSwapBuffers(window);
            glfwPollEvents();
        }

        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
        glfwDestroyWindow(window);
        glfwTerminate();
    }
};

int main(int argc, char *argv[]) {
    Application app{};
    if (!app.initialize()) {
        return -1;
    }
    if (!app.sceneSetup()) {
        return -1;
    }
    app.run();
}
