# OpenGL + CMake 基础框架

这是一个提供了在 Windows 和 macOS 上使用 [GLFW](https://www.glfw.org/)、[GLAD](https://glad.dav1d.de/)、[GLM](https://glm.g-truc.net/)、[stb_image.h](https://github.com/nothings/stb) 的基础框架。

框架所引用的第三方库均以源码形式提供。我们在以下环境下测试了该框架：
- Windows 11 x64
    - MSVC 17.13.6 (Microsoft Visual Studio 2022)
    - GCC 13.1.0 (MinGW-w64)
    - Clang 13.0.0 (MinGW-w64)
- macOS 14.5 (Sonoma) Intel
    - Apple Clang (14.0.0)
- macOS 15.6.1 (Sequoia) Apple Silicon
    - Apple Clang (17.0.0)

## 目录结构

```
.
├───external
│   ├───glad    [GLAD](https://glad.dav1d.de/)  OpenGL 加载器
│   ├───glfw    [GLFW](https://www.glfw.org/)   窗口和输入处理
│   ├───glm     [GLM](https://glm.g-truc.net/)  数学库
│   ├───happly  [happly](https://github.com/nmwsharp/happly)    PLY 模型加载
│   ├───imgui   [Dear ImGui](https://github.com/ocornut/imgui)  图形界面
│   └───stb     [stb_image.h](https://github.com/nothings/stb)  图像加载
├───resources   资源文件
├───src         源代码文件
├───.clang-format   代码格式化配置
├───CMakeLists.txt  CMake 构建脚本
├───CMakeRC.cmake   [CMakeRC](https://github.com/vector-of-bool/cmrc)  资源管理
└───README.md   本文档
```

## 框架使用

我们推荐使用 [Visual Studio Code](https://code.visualstudio.com/) 作为代码编辑器。你需要安装以下插件：
- CMake Tools
- C/C++ (ms-vscode.cpptools)

在 Windows 上，你可以使用 MinGW-w64 或 MSVC 作为编译器。VSCode 中，第一次打开项目时有选择编译器的选项，选择你想要的编译器即可。该菜单也可以通过快速指令 (Ctrl + Shift + P) 中的 `CMake: Select a Kit` 选项打开。

在 macOS 上，你可以使用 Clang 作为编译器。需要先安装 Xcode。具体的环境配置可以参考 VSCode 提供的教程 [Using Clang in Visual Studio Code](https://code.visualstudio.com/docs/cpp/config-clang-mac)。

如果你更喜欢命令行方式，也可以使用 CMake 命令行工具编译项目。在 Windows 上，你可能需要配置 MSVC 的环境变量。你可以在开始菜单中的 `Visual Studio 2022` 文件夹下找到 `x64 Native Tools Command Prompt for VS 2022` 以启动一个配置好了环境变量的命令行窗口。在项目根目录下（本文档所在的位置，和 CMakeLists.txt 文件同级）运行以下命令：

```bash
mkdir build
cd build
cmake ..
cmake --build . --config Release
```

## 加载资源

我们在项目中使用了 [CMakeRC](https://github.com/vector-of-bool/cmrc) 用于资源管理。你可以将资源文件放在 `resource` 目录下，我们已经在 `CMakeLists.txt` 中配置好了资源文件的链接。放在该目录下的文件会被自动打包进可执行文件中。

在代码中，你可以通过以下方式加载资源：

在代码开头包含资源声明宏：

```cpp
#include <cmrc/cmrc.hpp>
CMRC_DECLARE(resources);
```

在需要时根据路径加载文件：

```cpp
cmrc::filesystem fs = cmrc::resources::get_filesystem();
cmrc::file file = fs.open("resources/container.jpg");

// file 提供了指向数据的指针和数据大小
const char *data = file.begin();
size_t size = file.size();
```

## ImGui

代码中我们使用了一个轻量级的 GUI 框架，Dear ImGui。在 `main.cpp` 的 `Application::run()` 方法中包含了 ImGui 的示例代码。

```cpp
ImGui_ImplOpenGL3_NewFrame();
ImGui_ImplGlfw_NewFrame();
ImGui::NewFrame();
{
    // Begin 表示开始一个窗口
    ImGui::Begin("Dialog");
    ImGui::Text("Frame time: %.3f ms/frame (%.1f FPS)", 1000.0f / ImGui::GetIO().Framerate,
                ImGui::GetIO().Framerate);
    int cameraModeInt = static_cast<int>(cameraMode);
    ImGui::RadioButton("Perspective", &cameraModeInt, static_cast<int>(CameraMode::Perspective));
    ImGui::RadioButton("Orthographic", &cameraModeInt, static_cast<int>(CameraMode::Orthographic));
    cameraMode = static_cast<CameraMode>(cameraModeInt);

    // TODO 你可以在这里添加自己的 GUI 代码，例如：
    // if (ImGui::Button("MyButton")) {
    //     std::cerr << "MyButton clicked!" << std::endl;
    // }

    // 有 Begin 一定要有 End！
    ImGui::End();
}
ImGui::Render();
ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
```

可以参考官方仓库了解更多控件的用法：[Dear ImGui#Usage](https://github.com/ocornut/imgui?tab=readme-ov-file#usage)


## happly

为了方便加载 PLY 格式的 3D 模型，我们集成了 [happly](https://github.com/nmwsharp/happly) 这一 header-only 库。你可以参考其官方文档了解更多用法。

happly 可以从输入流加载模型，你可以将其与 CMakeRC 结合使用：

```cpp
cmrc::filesystem fs = cmrc::resources::get_filesystem();
cmrc::file file = fs.open("resources/your_model.ply");
std::istringstream iss(std::string(file.begin(), file.end()), std::ios_base::binary);

// 从输入流加载 PLY 数据
happly::PlyData data{iss};
// ...你的处理代码
```
