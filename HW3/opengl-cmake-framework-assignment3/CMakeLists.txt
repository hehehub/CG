cmake_minimum_required(VERSION 3.10)
project(opengl_cmake_demo)

set(CMAKE_CXX_STANDARD 17)
find_package(OpenGL REQUIRED)

if(APPLE)
    # macOS libraries
    find_library(COCOA_LIBRARY Cocoa)
    find_library(OpenGL_LIBRARY OpenGL)
    find_library(IO_KIT_LIBRARY IOKit)
endif()

# cmrc
include(CMakeRC.cmake)
# 自动发现 resources 目录下的所有文件
file(GLOB_RECURSE RESOURCE_FILES 
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/*"
)
# 将绝对路径转换为相对于源目录的路径
set(RESOURCE_FILES_RELATIVE)
foreach(file ${RESOURCE_FILES})
    file(RELATIVE_PATH rel_file "${CMAKE_CURRENT_SOURCE_DIR}" "${file}")
    list(APPEND RESOURCE_FILES_RELATIVE "${rel_file}")
endforeach()

cmrc_add_resource_library(app-resources
    NAMESPACE resources
    ${RESOURCE_FILES_RELATIVE}
)

file(GLOB_RECURSE APPLICATION_SOURCES src/*.cpp src/*.h src/*.hpp src/*.cc src/*.c)
add_executable(opengl_cmake_demo ${APPLICATION_SOURCES})
target_link_libraries(opengl_cmake_demo PRIVATE app-resources)

# glfw 3.4
add_subdirectory(external/glfw)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)

# glm 1.0.1
add_library(glm INTERFACE)
target_include_directories(glm INTERFACE external/glm)

# glad
add_library(glad external/glad/src/glad.c)
target_include_directories(glad PUBLIC external/glad/include)

# imgui 1.8.5
file(GLOB IMGUI_SRC external/imgui/src/*.cpp)
file(GLOB IMGUI_INCLUDE external/imgui/include/*.h)
add_library(imgui
    ${IMGUI_SRC}
    ${IMGUI_INCLUDE})
target_include_directories(imgui PUBLIC external/imgui/include)
target_include_directories(imgui PRIVATE external/glfw/include)

# stb
add_library(stb_image external/stb/stb_image_impl.c external/stb/stb_image_write_impl.c)
target_include_directories(stb_image PUBLIC external/stb)

# happly
add_library(happly INTERFACE)
target_include_directories(happly INTERFACE external/happly)

# link third-party libraries
target_link_libraries(opengl_cmake_demo PRIVATE glfw glm glad imgui stb_image happly ${OPENGL_LIBRARIES})

if(APPLE)
    # macOS libraries
    target_link_libraries(opengl_cmake_demo PRIVATE ${COCOA_LIBRARY} ${OpenGL_LIBRARY} ${IO_KIT_LIBRARY})
endif()

if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/resources)
    add_custom_target(copy-runtime-files ALL
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/resources ${CMAKE_CURRENT_BINARY_DIR}/resources
    )
    add_dependencies(opengl_cmake_demo copy-runtime-files)
endif()
