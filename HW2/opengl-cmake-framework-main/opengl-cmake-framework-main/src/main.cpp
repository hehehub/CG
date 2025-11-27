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
#include "shader.hpp"

// We use cmrc to embed assets into the binary
#include <cmrc/cmrc.hpp>
CMRC_DECLARE(resources);

#include <algorithm>
#include <array>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

// 简单的场景文件解析器
class SceneFileParser {
  public:
    struct SceneObject {
        std::string type;
        glm::vec3 position;
        glm::vec3 scale;
        glm::vec3 color;
        std::string motionType;
        glm::vec3 motionParams;
        float motionSpeed = 0.0f;
        bool isStopped = false; // 是否因为碰撞而停止
    };

    static std::vector<SceneObject> parseSceneFile(const std::string &filename) {
        std::vector<SceneObject> objects;
        std::ifstream file(filename);

        if (!file.is_open()) {
            std::cerr << "无法打开场景文件: " << filename << std::endl;
            return objects;
        }

        std::string line;
        int lineNumber = 0;

        while (std::getline(file, line)) {
            lineNumber++;

            // 跳过空行和注释行
            if (line.empty() || line[0] == '#') {
                continue;
            }

            // 解析对象行
            SceneObject obj = parseObjectLine(line);
            if (!obj.type.empty()) {
                objects.push_back(obj);
            }
        }

        file.close();
        return objects;
    }

  private:
    static SceneObject parseObjectLine(const std::string &line) {
        SceneObject obj;
        std::istringstream iss(line);
        std::string token;

        // 解析 "object"
        if (!(iss >> token) || token != "object") {
            return obj;
        }

        // 解析类型
        if (!(iss >> obj.type)) {
            return obj;
        }

        // 解析位置
        if (!(iss >> token) || token != "pos") {
            return obj;
        }
        float x, y, z;
        if (!(iss >> x >> y >> z)) {
            return obj;
        }
        obj.position = glm::vec3(x, y, z);

        // 解析缩放
        if (!(iss >> token) || token != "scale") {
            return obj;
        }
        float sx, sy, sz;
        if (!(iss >> sx >> sy >> sz)) {
            return obj;
        }
        obj.scale = glm::vec3(sx, sy, sz);

        // 解析颜色
        if (!(iss >> token) || token != "color") {
            return obj;
        }
        float r, g, b;
        if (!(iss >> r >> g >> b)) {
            return obj;
        }
        obj.color = glm::vec3(r, g, b);

        // 如果是动态对象，解析运动参数
        if (obj.type == "dynamic") {
            if (!(iss >> token) || token != "motion") {
                return obj;
            }

            if (!(iss >> obj.motionType)) {
                return obj;
            }

            if (obj.motionType == "circle") {
                // 解析圆周运动参数
                if (!(iss >> token) || token != "radius") {
                    return obj;
                }
                float radius;
                if (!(iss >> radius)) {
                    return obj;
                }

                if (!(iss >> token) || token != "speed") {
                    return obj;
                }
                if (!(iss >> obj.motionSpeed)) {
                    return obj;
                }

                if (!(iss >> token) || token != "axis") {
                    return obj;
                }
                float ax, ay, az;
                if (!(iss >> ax >> ay >> az)) {
                    return obj;
                }
                obj.motionParams = glm::vec3(radius, ay, az);
            } else if (obj.motionType == "linear") {
                // 解析线性运动参数
                if (!(iss >> token) || token != "vel") {
                    return obj;
                }
                float vx, vy, vz;
                if (!(iss >> vx >> vy >> vz)) {
                    return obj;
                }
                obj.motionParams = glm::vec3(vx, vy, vz);
            }
        }

        return obj;
    }
};

struct AABB {
    glm::vec3 min;
    glm::vec3 max;

    // 判断与另一个AABB是否相交
    bool intersects(const AABB &other) const {
        return (min.x <= other.max.x && max.x >= other.min.x) && (min.y <= other.max.y && max.y >= other.min.y) &&
               (min.z <= other.max.z && max.z >= other.min.z);
    }

    // 判断点是否在AABB内
    bool contains(const glm::vec3 &point) const {
        return (point.x >= min.x && point.x <= max.x) && (point.y >= min.y && point.y <= max.y) &&
               (point.z >= min.z && point.z <= max.z);
    }
};

AABB getObjectAABB(const SceneFileParser::SceneObject &obj, const glm::vec3 &pos) {
    glm::vec3 halfScale = obj.scale * 0.5f;
    return {pos - halfScale, pos + halfScale};
}

AABB getCameraAABB(const glm::vec3 &camPos, float camSize = 0.3f) {
    glm::vec3 half = glm::vec3(camSize * 0.5f);
    return {camPos - half, camPos + half};
}

constexpr char vertexShaderSource[] = R"(
    #version 410 core
    layout (location = 0) in vec3 aPos;
    layout (location = 1) in vec3 aColor;
    
    uniform mat4 model;
    uniform mat4 view;
    uniform mat4 projection;
    
    out vec3 ourColor;
    
    void main()
    {
        gl_Position = projection * view * model * vec4(aPos, 1.0);
        ourColor = aColor;
    }
    )";

constexpr char fragmentShaderSource[] = R"(
    #version 410 core
    in vec3 ourColor;
    out vec4 FragColor;
    
    void main()
    {
        FragColor = vec4(ourColor, 1.0);
    }
    )";

// 后处理着色器
constexpr char postprocessVertexShader[] = R"(
#version 410 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec2 aTexCoord;

out vec2 TexCoord;

void main()
{
    gl_Position = vec4(aPos, 1.0);
    TexCoord = aTexCoord;
}
)";

constexpr char postprocessFragmentShader[] = R"(
#version 410 core
in vec2 TexCoord;
out vec4 FragColor;

uniform sampler2D screenTexture;
uniform bool filterEnabled;

void main()
{
    vec3 color = texture(screenTexture, TexCoord).rgb;
    
    if (filterEnabled) {
        // 反相滤镜
        color = vec3(1.0 - color);
    }
    
    FragColor = vec4(color, 1.0);
}
)";

struct Application {
    GLFWwindow *window = nullptr;
    int framebufferWidth = 800;
    int framebufferHeight = 600;
    bool cameraCollided = false;
    float collisionMsgTimer = 0.0f;
    bool objectCollided = false;
    float objectCollisionMsgTimer = 0.0f;

    // Scene setup variables can go here
    Shader shader{};
    // Skybox
    Shader skyboxShader{};
    GLuint skyboxVAO{}, skyboxVBO{};
    GLuint cubemapTex{};
    GLuint cubeVAO{}, cubeVBO{}, cubeEBO{};
    GLuint texture1{}, texture2{};
    enum class CameraMode : int { Perspective, Orthographic } cameraMode;
    Camera camera{};

    // 场景对象
    std::vector<SceneFileParser::SceneObject> sceneObjects;
    float animationTime = 0.0f;

    // 帧缓冲和后处理
    GLuint framebuffer{}, framebufferTexture{}, framebufferRBO{};
    GLuint screenQuadVAO{}, screenQuadVBO{};
    Shader postprocessShader{};
    bool filterEnabled = false;
    bool tabPressedLastFrame = false;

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

        // 重新创建帧缓冲以匹配新的窗口大小
        app->resizeFramebuffer();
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
        // 加载场景文件
        sceneObjects = SceneFileParser::parseSceneFile("../scene.txt");

        // TODO You can create your scene here
        shader.loadSource(vertexShaderSource, fragmentShaderSource);

        glEnable(GL_DEPTH_TEST);
        glClearDepth(1.0f);

        // camera
        cameraMode = CameraMode::Perspective;
        camera.position = glm::vec3(0.0f, -5.0f, 0.0f);
        camera.viewDirection = glm::vec3(0.0f, 1.0f, 0.0f);

        // clang-format off
        // Cube vertices
        float cube_vertices[] = {
            // positions         // colors         // texture coords
            -0.5f, -0.5f, -0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
             0.5f, -0.5f, -0.5f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f,
             0.5f,  0.5f, -0.5f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f,
            -0.5f,  0.5f, -0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f,

            -0.5f, -0.5f,  0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
             0.5f, -0.5f,  0.5f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f,
             0.5f,  0.5f,  0.5f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f,
            -0.5f,  0.5f,  0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f,

            -0.5f,  0.5f,  0.5f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f,
            -0.5f,  0.5f, -0.5f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f,
            -0.5f, -0.5f, -0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f,
            -0.5f, -0.5f,  0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,

             0.5f,  0.5f,  0.5f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f,
             0.5f,  0.5f, -0.5f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f,
             0.5f, -0.5f, -0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f,
             0.5f, -0.5f,  0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,

            -0.5f, -0.5f, -0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f,
             0.5f, -0.5f, -0.5f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f,
             0.5f, -0.5f,  0.5f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f,
            -0.5f, -0.5f,  0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,

            -0.5f,  0.5f, -0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f,
             0.5f,  0.5f, -0.5f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f,
             0.5f,  0.5f,  0.5f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f,
            -0.5f,  0.5f,  0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
        };
        // clang-format on

        // clang-format off
        unsigned int cube_indices[] = {
            0, 1, 2,
            2, 3, 0,
            4, 5, 6,
            6, 7, 4,
            8, 9, 10,
            10, 11, 8,
            12, 13, 14,
            14, 15, 12,
            16, 17, 18,
            18, 19, 16,
            20, 21, 22,
            22, 23, 20,
        };
        // clang-format on

        glGenVertexArrays(1, &cubeVAO);
        glGenBuffers(1, &cubeVBO);
        glGenBuffers(1, &cubeEBO);
        // bind the Vertex Array Object first, then bind and set vertex buffer(s), and then configure vertex
        // attributes(s).
        glBindVertexArray(cubeVAO);

        glBindBuffer(GL_ARRAY_BUFFER, cubeVBO);
        glBufferData(GL_ARRAY_BUFFER, sizeof(cube_vertices), cube_vertices, GL_STATIC_DRAW);

        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, cubeEBO);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(cube_indices), cube_indices, GL_STATIC_DRAW);

        // position attribute
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), reinterpret_cast<void *>(0));
        glEnableVertexAttribArray(0);
        // color attribute
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), reinterpret_cast<void *>(3 * sizeof(float)));
        glEnableVertexAttribArray(1);

        // --- Skybox setup (cmrc like container.jpg/awesomeface.png) ---
        constexpr char skyboxVS[] = R"(
#version 410 core
layout (location = 0) in vec3 aPos;
out vec3 TexCoord;
uniform mat4 view;
uniform mat4 projection;
void main(){
    vec4 pos = projection * mat4(mat3(view)) * vec4(aPos, 1.0);
    gl_Position = pos.xyww; // depth = 1.0
    TexCoord = aPos;
}
)";
        constexpr char skyboxFS[] = R"(
#version 410 core
in vec3 TexCoord;
out vec4 FragColor;
uniform samplerCube skybox;
void main(){ FragColor = texture(skybox, TexCoord); }
)";
        skyboxShader.loadSource(skyboxVS, skyboxFS);

        // Skybox cube vertices
        float skyboxVertices[] = {-1.0f, 1.0f,  -1.0f, -1.0f, -1.0f, -1.0f, 1.0f,  -1.0f, -1.0f,
                                  1.0f,  -1.0f, -1.0f, 1.0f,  1.0f,  -1.0f, -1.0f, 1.0f,  -1.0f,

                                  -1.0f, -1.0f, 1.0f,  -1.0f, -1.0f, -1.0f, -1.0f, 1.0f,  -1.0f,
                                  -1.0f, 1.0f,  -1.0f, -1.0f, 1.0f,  1.0f,  -1.0f, -1.0f, 1.0f,

                                  1.0f,  -1.0f, -1.0f, 1.0f,  -1.0f, 1.0f,  1.0f,  1.0f,  1.0f,
                                  1.0f,  1.0f,  1.0f,  1.0f,  1.0f,  -1.0f, 1.0f,  -1.0f, -1.0f,

                                  -1.0f, -1.0f, 1.0f,  -1.0f, 1.0f,  1.0f,  1.0f,  1.0f,  1.0f,
                                  1.0f,  1.0f,  1.0f,  1.0f,  -1.0f, 1.0f,  -1.0f, -1.0f, 1.0f,

                                  -1.0f, 1.0f,  -1.0f, 1.0f,  1.0f,  -1.0f, 1.0f,  1.0f,  1.0f,
                                  1.0f,  1.0f,  1.0f,  -1.0f, 1.0f,  1.0f,  -1.0f, 1.0f,  -1.0f,

                                  -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, 1.0f,  1.0f,  -1.0f, -1.0f,
                                  1.0f,  -1.0f, -1.0f, -1.0f, -1.0f, 1.0f,  1.0f,  -1.0f, 1.0f};
        glGenVertexArrays(1, &skyboxVAO);
        glGenBuffers(1, &skyboxVBO);
        glBindVertexArray(skyboxVAO);
        glBindBuffer(GL_ARRAY_BUFFER, skyboxVBO);
        glBufferData(GL_ARRAY_BUFFER, sizeof(skyboxVertices), skyboxVertices, GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void *)0);
        glBindVertexArray(0);

        // Load cubemap with cmrc (same fs.open pattern)
        auto loadCubemap = [&](const std::array<std::string, 6> &faces) -> bool {
            try {
                cmrc::embedded_filesystem fs = cmrc::resources::get_filesystem();
                GLuint tex{};
                glGenTextures(1, &tex);
                glBindTexture(GL_TEXTURE_CUBE_MAP, tex);
                for (int i = 0; i < 6; ++i) {
                    auto file = fs.open(faces[i].c_str());
                    Image img;
                    img.loadFromMemory(file.begin(), file.size());
                    if (img.data.empty()) {
                        glDeleteTextures(1, &tex);
                        return false;
                    }
                    GLenum fmt = (img.channels == 4) ? GL_RGBA : GL_RGB;
                    glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, 0, fmt, img.width, img.height, 0, fmt,
                                 GL_UNSIGNED_BYTE, img.data.data());
                }
                glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
                cubemapTex = tex;
                return true;
            } catch (...) {
                return false;
            }
        };

        const std::array<std::string, 6> facesJpg = {"resources/skybox/right.jpg", "resources/skybox/left.jpg",
                                                     "resources/skybox/top.jpg",   "resources/skybox/bottom.jpg",
                                                     "resources/skybox/front.jpg", "resources/skybox/back.jpg"};
        const std::array<std::string, 6> facesPng = {"resources/skybox/right.png", "resources/skybox/left.png",
                                                     "resources/skybox/top.png",   "resources/skybox/bottom.png",
                                                     "resources/skybox/front.png", "resources/skybox/back.png"};
        bool ok = loadCubemap(facesJpg) || loadCubemap(facesPng);
        if (!ok) {
            std::cerr << "Failed to load skybox images from resources/skybox.\n";
        }

        // texture 1
        // ---------
        glGenTextures(1, &texture1);
        glBindTexture(GL_TEXTURE_2D, texture1);
        // set the texture wrapping parameters
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        // set texture wrapping to GL_REPEAT (default wrapping method)
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        // set texture filtering parameters
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        // load image, create texture and generate mipmaps
        Image img1;
        // We use cmrc to load the embedded resources
        // TODO put the resources you want to embed into the `resources` folder
        cmrc::embedded_filesystem fs = cmrc::resources::get_filesystem();
        auto file1 = fs.open("resources/container.jpg");
        img1.loadFromMemory(file1.begin(), file1.size());
        if (!img1.data.empty()) {
            // * NOTE: the container.jpg is in RGB format, if you use other images, make sure to check the number of
            // channels
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, img1.width, img1.height, 0, GL_RGB, GL_UNSIGNED_BYTE,
                         img1.data.data());
            glGenerateMipmap(GL_TEXTURE_2D);
        } else {
            std::cerr << "Failed to load texture1: resources/container.jpg" << std::endl;
            return false;
        }

        // texture 2
        // ---------
        glGenTextures(1, &texture2);
        glBindTexture(GL_TEXTURE_2D, texture2);
        // set the texture wrapping parameters
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S,
                        GL_REPEAT); // set texture wrapping to GL_REPEAT (default wrapping method)
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        // set texture filtering parameters
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        // load image, create texture and generate mipmaps
        Image img2;
        auto file2 = fs.open("resources/awesomeface.png");
        img2.loadFromMemory(file2.begin(), file2.size());
        if (!img2.data.empty()) {
            // * NOTE: the awesomeface.png has transparency and thus an alpha channel, so make sure to tell OpenGL the
            // data type is of GL_RGBA
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, img2.width, img2.height, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                         img2.data.data());
            glGenerateMipmap(GL_TEXTURE_2D);
        } else {
            std::cerr << "Failed to load texture2: resources/awesomeface.png" << std::endl;
            return false;
        }

        // tell opengl for each sampler to which texture unit it belongs to (only has to be done once)
        shader.use(); // don't forget to activate/use the shader before setting uniforms!
        shader.setInt("texture1", 0);
        shader.setInt("texture2", 1);
        shader.release();

        glBindVertexArray(0);                     // unbind VAO
        glBindBuffer(GL_ARRAY_BUFFER, 0);         // unbind VBO
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0); // unbind EBO

        // 自动设置摄像机初始位置和朝向
        if (!sceneObjects.empty()) {
            glm::vec3 center(0.0f);
            for (const auto &obj : sceneObjects) {
                center += obj.position;
            }
            center /= static_cast<float>(sceneObjects.size());
            camera.position = center + glm::vec3(0.0f, 0.0f, 6.0f); // 视点在物体前方
            camera.viewDirection = glm::normalize(center - camera.position);
        } else {
            camera.position = glm::vec3(0.0f, 0.0f, 6.0f);
            camera.viewDirection = glm::vec3(0.0f, 0.0f, -1.0f);
        }
        camera.up = glm::vec3(0.0f, 1.0f, 0.0f);

        // 初始化帧缓冲和后处理
        setupFramebuffer();
        setupPostprocessShader();

        return true;
    }

    void setupFramebuffer() {
        // 创建帧缓冲
        glGenFramebuffers(1, &framebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);

        // 创建纹理附件
        glGenTextures(1, &framebufferTexture);
        glBindTexture(GL_TEXTURE_2D, framebufferTexture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, framebufferWidth, framebufferHeight, 0, GL_RGB, GL_UNSIGNED_BYTE,
                     nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, framebufferTexture, 0);

        // 创建渲染缓冲对象作为深度和模板附件
        glGenRenderbuffers(1, &framebufferRBO);
        glBindRenderbuffer(GL_RENDERBUFFER, framebufferRBO);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, framebufferWidth, framebufferHeight);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, framebufferRBO);

        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            std::cerr << "帧缓冲不完整!" << std::endl;
        }

        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    void setupPostprocessShader() {
        // 加载后处理着色器
        postprocessShader.loadSource(postprocessVertexShader, postprocessFragmentShader);

        // 创建全屏四边形
        float quadVertices[] = {// 位置       // 纹理坐标
                                -1.0f, 1.0f, 0.0f, 1.0f, -1.0f, -1.0f, 0.0f, 0.0f, 1.0f, -1.0f, 1.0f, 0.0f,

                                -1.0f, 1.0f, 0.0f, 1.0f, 1.0f,  -1.0f, 1.0f, 0.0f, 1.0f, 1.0f,  1.0f, 1.0f};

        glGenVertexArrays(1, &screenQuadVAO);
        glGenBuffers(1, &screenQuadVBO);
        glBindVertexArray(screenQuadVAO);
        glBindBuffer(GL_ARRAY_BUFFER, screenQuadVBO);
        glBufferData(GL_ARRAY_BUFFER, sizeof(quadVertices), &quadVertices, GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void *)0);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void *)(2 * sizeof(float)));
        glBindVertexArray(0);
    }

    void resizeFramebuffer() {
        // 删除旧的帧缓冲资源
        if (framebufferTexture != 0) {
            glDeleteTextures(1, &framebufferTexture);
        }
        if (framebufferRBO != 0) {
            glDeleteRenderbuffers(1, &framebufferRBO);
        }
        if (framebuffer != 0) {
            glDeleteFramebuffers(1, &framebuffer);
        }

        // 重新创建帧缓冲
        glGenFramebuffers(1, &framebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);

        // 重新创建纹理附件
        glGenTextures(1, &framebufferTexture);
        glBindTexture(GL_TEXTURE_2D, framebufferTexture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, framebufferWidth, framebufferHeight, 0, GL_RGB, GL_UNSIGNED_BYTE,
                     nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, framebufferTexture, 0);

        // 重新创建渲染缓冲对象
        glGenRenderbuffers(1, &framebufferRBO);
        glBindRenderbuffer(GL_RENDERBUFFER, framebufferRBO);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, framebufferWidth, framebufferHeight);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, framebufferRBO);

        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            std::cerr << "帧缓冲不完整!" << std::endl;
        }

        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    double lastTime{};
    double lastX{}, lastY{};
    bool dragging{};
    void control() {
        static bool firstMouse = true;
        static double lastX = framebufferWidth / 2.0;
        static double lastY = framebufferHeight / 2.0;
        static float yaw = -90.0f; // 初始朝向为Z负轴
        static float pitch = 0.0f;

        float moveSpeed = 5.0f;
        float mouseSensitivity = 0.1f;

        // 鼠标控制视角（无需按键，只要窗口激活就响应）
        double xpos, ypos;
        glfwGetCursorPos(window, &xpos, &ypos);
        if (firstMouse) {
            lastX = xpos;
            lastY = ypos;
            firstMouse = false;
        }
        float xoffset = static_cast<float>(xpos - lastX);
        float yoffset = static_cast<float>(lastY - ypos); // 注意y方向反向
        lastX = xpos;
        lastY = ypos;

        xoffset *= mouseSensitivity;
        yoffset *= mouseSensitivity;

        yaw += xoffset;
        pitch += yoffset;
        // 限制pitch，防止翻转
        pitch = std::max(-89.0f, std::min(89.0f, pitch));

        // 计算新的前向向量
        glm::vec3 front;
        front.x = cos(glm::radians(pitch)) * cos(glm::radians(yaw));
        front.y = sin(glm::radians(pitch));
        front.z = cos(glm::radians(pitch)) * sin(glm::radians(yaw));
        camera.viewDirection = glm::normalize(front);

        // 始终锁定up为世界Y轴
        camera.up = glm::vec3(0.0f, 1.0f, 0.0f);

        // 键盘控制移动
        float deltaTime = 0.016f; // 固定帧时间，建议用真实帧时间
        glm::vec3 right = glm::normalize(glm::cross(camera.viewDirection, camera.up));
        glm::vec3 moveFront = glm::normalize(glm::vec3(camera.viewDirection.x, 0.0f, camera.viewDirection.z));
        glm::vec3 newPos = camera.position;
        if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS)
            newPos += moveSpeed * deltaTime * moveFront;
        if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS)
            newPos -= moveSpeed * deltaTime * moveFront;
        if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS)
            newPos -= right * moveSpeed * deltaTime;
        if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS)
            newPos += right * moveSpeed * deltaTime;
        if (glfwGetKey(window, GLFW_KEY_SPACE) == GLFW_PRESS)
            newPos += moveSpeed * deltaTime * camera.up;
        if (glfwGetKey(window, GLFW_KEY_LEFT_CONTROL) == GLFW_PRESS)
            newPos -= moveSpeed * deltaTime * camera.up;

        AABB camBox = getCameraAABB(newPos);
        bool collided = false;
        for (const auto &obj : sceneObjects) {
            glm::vec3 objPos = obj.position;
            if (obj.type == "dynamic" && !obj.isStopped) {
                if (obj.motionType == "circle") {
                    float radius = obj.motionParams.x;
                    float angle = animationTime * obj.motionSpeed;
                    objPos.x += radius * cos(angle);
                    objPos.y += radius * sin(angle);
                } else if (obj.motionType == "linear") {
                    objPos += obj.motionParams * animationTime;
                }
            }
            AABB objBox = getObjectAABB(obj, objPos);
            if (camBox.intersects(objBox)) {
                collided = true;
                break;
            }
        }
        if (!collided) {
            camera.position = newPos;
        }

        cameraCollided = collided;
        if (collided) {
            collisionMsgTimer = 2.0f; // 显示2秒
        }
    }

    void run() {
        glClearColor(0.3f, 0.2f, 0.3f, 1.0f);

        // Main render loop
        while (!glfwWindowShouldClose(window)) {
            // 绑定帧缓冲
            glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);

            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            // TODO You can update your scene here
            control();

            // Draw skybox first
            {
                glDepthMask(GL_FALSE);
                glDepthFunc(GL_LEQUAL);
                skyboxShader.use();
                glm::mat4 viewMatrix = camera.view();
                skyboxShader.setMat4("view", viewMatrix);
                glm::mat4 projectionMatrix;
                float aspect = static_cast<float>(framebufferWidth) / static_cast<float>(framebufferHeight);
                if (cameraMode == CameraMode::Perspective) {
                    projectionMatrix = glm::perspective(glm::radians(45.0f), aspect, 0.01f, 200.0f);
                } else {
                    float orthoHeight = 2.0f;
                    float orthoWidth = orthoHeight * aspect;
                    projectionMatrix = glm::ortho(-orthoWidth, orthoWidth, -orthoHeight, orthoHeight, 0.01f, 200.0f);
                }
                skyboxShader.setMat4("projection", projectionMatrix);
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_CUBE_MAP, cubemapTex);
                glBindVertexArray(skyboxVAO);
                glDrawArrays(GL_TRIANGLES, 0, 36);
                glBindVertexArray(0);
                skyboxShader.release();
                glDepthFunc(GL_LESS);
                glDepthMask(GL_TRUE);
            }

            // 更新动画时间
            animationTime += 0.016f; // 假设60FPS，每帧约16ms
            if (collisionMsgTimer > 0.0f) {
                collisionMsgTimer -= 0.016f;
            }
            if (objectCollisionMsgTimer > 0.0f) {
                objectCollisionMsgTimer -= 0.016f;
            }

            // TODO Draw your scene here
            shader.use();
            {
                // bind textures on corresponding texture units
                // glActiveTexture(GL_TEXTURE0);
                // glBindTexture(GL_TEXTURE_2D, texture1);
                // glActiveTexture(GL_TEXTURE1);
                // glBindTexture(GL_TEXTURE_2D, texture2);

                // bind VAO
                glBindVertexArray(cubeVAO);

                // 设置视图和投影矩阵（对所有物体都相同）
                glm::mat4 viewMatrix = camera.view();
                shader.setMat4("view", viewMatrix);
                glm::mat4 projectionMatrix;
                float aspect = static_cast<float>(framebufferWidth) / static_cast<float>(framebufferHeight);
                if (cameraMode == CameraMode::Perspective) {
                    projectionMatrix = glm::perspective(glm::radians(45.0f), aspect, 0.01f, 50.0f);
                } else {
                    float orthoHeight = 2.0f;
                    float orthoWidth = orthoHeight * aspect;
                    projectionMatrix = glm::ortho(-orthoWidth, orthoWidth, -orthoHeight, orthoHeight, 0.01f, 50.0f);
                }
                shader.setMat4("projection", projectionMatrix);

                glDisableVertexAttribArray(1);

                // 物体与物体之间碰撞检测
                objectCollided = false;
                std::vector<glm::vec3> dynamicPositions(sceneObjects.size());

                // 首先计算所有物体的当前位置（只有未停止的动态物体才计算动画）
                for (size_t i = 0; i < sceneObjects.size(); ++i) {
                    dynamicPositions[i] = sceneObjects[i].position;
                    if (sceneObjects[i].type == "dynamic" && !sceneObjects[i].isStopped) {
                        if (sceneObjects[i].motionType == "circle") {
                            float radius = sceneObjects[i].motionParams.x;
                            float angle = animationTime * sceneObjects[i].motionSpeed;
                            dynamicPositions[i].x += radius * cos(angle);
                            dynamicPositions[i].y += radius * sin(angle);
                        } else if (sceneObjects[i].motionType == "linear") {
                            dynamicPositions[i] += sceneObjects[i].motionParams * animationTime;
                        }
                    }
                }

                // 检查动态物体与相机的碰撞
                for (size_t i = 0; i < sceneObjects.size(); ++i) {
                    if (sceneObjects[i].type == "dynamic") {
                        AABB objectBox = getObjectAABB(sceneObjects[i], dynamicPositions[i]);
                        AABB cameraBox = getCameraAABB(camera.position);
                        if (objectBox.intersects(cameraBox)) {
                            if (!sceneObjects[i].isStopped) {
                                sceneObjects[i].isStopped = true;
                                sceneObjects[i].position = dynamicPositions[i]; // 保存当前位置
                            }
                            objectCollided = true;
                            objectCollisionMsgTimer = 2.0f;
                        }
                    }
                }

                // 检查所有物体之间的碰撞
                for (size_t i = 0; i < sceneObjects.size(); ++i) {
                    for (size_t j = i + 1; j < sceneObjects.size(); ++j) {
                        AABB boxA = getObjectAABB(sceneObjects[i], dynamicPositions[i]);
                        AABB boxB = getObjectAABB(sceneObjects[j], dynamicPositions[j]);
                        if (boxA.intersects(boxB)) {
                            // 如果动态物体与静态物体碰撞，停止动态物体
                            if (sceneObjects[i].type == "dynamic" && sceneObjects[j].type == "static") {
                                sceneObjects[i].isStopped = true;
                                sceneObjects[i].position = dynamicPositions[i]; // 保存当前位置
                            } else if (sceneObjects[j].type == "dynamic" && sceneObjects[i].type == "static") {
                                sceneObjects[j].isStopped = true;
                                sceneObjects[j].position = dynamicPositions[j]; // 保存当前位置
                            }
                            objectCollided = true;
                            objectCollisionMsgTimer = 2.0f; // 显示2秒
                        }
                    }
                }

                // 绘制所有场景对象
                for (size_t i = 0; i < sceneObjects.size(); ++i) {
                    const auto &obj = sceneObjects[i];
                    glm::mat4 modelMatrix = glm::mat4(1.0f);

                    // 使用预计算的位置（包含碰撞检测结果）
                    glm::vec3 currentPos = dynamicPositions[i];

                    // 应用变换
                    modelMatrix = glm::translate(modelMatrix, currentPos);
                    modelMatrix = glm::scale(modelMatrix, obj.scale);

                    shader.setMat4("model", modelMatrix);

                    // 保持原来的颜色，不改变
                    glVertexAttrib3f(1, obj.color.r, obj.color.g, obj.color.b);
                    glDrawElements(GL_TRIANGLES, 36, GL_UNSIGNED_INT, 0);
                }

                glEnableVertexAttribArray(1);
                glBindVertexArray(0);
            }
            shader.release();

            // Adds a simple ImGui window
            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplGlfw_NewFrame();
            ImGui::NewFrame();
            {
                ImGui::Begin("scene controller info");
                ImGui::Text("frame time: %.3f ms/frame (%.1f FPS)", 1000.0f / ImGui::GetIO().Framerate,
                            ImGui::GetIO().Framerate);

                // 相机模式选择
                int cameraModeInt = static_cast<int>(cameraMode);
                ImGui::RadioButton("perspective projection", &cameraModeInt, static_cast<int>(CameraMode::Perspective));
                ImGui::RadioButton("rectangular projection", &cameraModeInt,
                                   static_cast<int>(CameraMode::Orthographic));
                cameraMode = static_cast<CameraMode>(cameraModeInt);

                ImGui::Separator();
                ImGui::Text("object in scene (load from scene.txt):");
                ImGui::Text("object number: %zu", sceneObjects.size());

                for (size_t i = 0; i < sceneObjects.size(); i++) {
                    const auto &obj = sceneObjects[i];
                    ImGui::Text("  object %zu (%s): position (%.1f, %.1f, %.1f)", i + 1, obj.type.c_str(),
                                obj.position.x, obj.position.y, obj.position.z);
                    if (obj.type == "dynamic") {
                        if (obj.isStopped) {
                            ImGui::Text("  status: STOPPED (collision)");
                        } else {
                            ImGui::Text("  move: %s, speed: %.1f", obj.motionType.c_str(), obj.motionSpeed);
                        }
                    }
                }

                ImGui::Separator();
                ImGui::Text("post-processing:");
                if (filterEnabled) {
                    ImGui::TextColored(ImVec4(0, 1, 0, 1), "Filter: ENABLED (inverse)");
                } else {
                    ImGui::Text("Filter: DISABLED");
                }

                ImGui::Separator();
                ImGui::Text("instructions:");
                ImGui::Text("WASD - move camera");
                ImGui::Text("space/lctrl - move up/down");
                ImGui::Text("Tab - toggle filter");
                ImGui::Text("Esc - exit");

                ImGui::End();

                if (collisionMsgTimer > 0.0f) {
                    ImGui::SetNextWindowPos(ImVec2(10, framebufferHeight - 60), ImGuiCond_Always);
                    ImGui::SetNextWindowBgAlpha(0.7f); // 半透明
                    ImGui::Begin("CollisionMsg", nullptr,
                                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                     ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove |
                                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                                     ImGuiWindowFlags_NoNav);
                    ImGui::TextColored(ImVec4(1, 0.2f, 0.2f, 1), "Camera collided with an object.");
                    ImGui::End();
                }
                if (objectCollisionMsgTimer > 0.0f) {
                    ImGui::SetNextWindowPos(ImVec2(10, framebufferHeight - 90), ImGuiCond_Always);
                    ImGui::SetNextWindowBgAlpha(0.7f);
                    ImGui::Begin("ObjectCollisionMsg", nullptr,
                                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                     ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove |
                                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                                     ImGuiWindowFlags_NoNav);
                    ImGui::TextColored(ImVec4(1, 0.6f, 0.1f, 1), "Object collided with another object.");
                    ImGui::End();
                }
            }
            ImGui::Render();
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

            // 绑定到默认帧缓冲（0）并执行后处理
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glDisable(GL_DEPTH_TEST);
            glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);

            // 使用后处理着色器
            postprocessShader.use();
            glBindVertexArray(screenQuadVAO);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, framebufferTexture);
            postprocessShader.setBool("filterEnabled", filterEnabled);
            glDrawArrays(GL_TRIANGLES, 0, 6);
            glBindVertexArray(0);
            postprocessShader.release();

            GLenum err;
            while ((err = glGetError()) != GL_NO_ERROR) {
                std::cerr << "OpenGL error: " << err << std::endl;
            }
            // Tab键切换滤镜
            bool tabPressed = glfwGetKey(window, GLFW_KEY_TAB) == GLFW_PRESS;
            if (tabPressed && !tabPressedLastFrame) {
                filterEnabled = !filterEnabled;
            }
            tabPressedLastFrame = tabPressed;

            // Exits on ESC key press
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
