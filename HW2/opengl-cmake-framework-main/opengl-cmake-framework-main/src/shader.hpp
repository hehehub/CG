/**
 * https://github.com/JoeyDeVries/LearnOpenGL/blob/master/includes/learnopengl/shader.h
 * This file from the learnopengl.com website is licensed under CC BY-NC 4.0.
 *
 * We added minor modifications to the original file.
 */
#ifndef SHADER_HPP
#define SHADER_HPP

#include <glad/glad.h>
#include <glm/glm.hpp>

#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#if __cplusplus >= 201703L
#include <string_view>
#endif

class Shader {
  public:
    unsigned int ID{};
    bool loadSource(const std::string &vertexSource, const std::string &fragmentSource) {
        return loadSource(vertexSource.c_str(), vertexSource.size(), fragmentSource.c_str(), fragmentSource.size());
    }
#if __cplusplus >= 201703L
    bool loadSource(std::string_view vertexSource, std::string_view fragmentSource) {
        return loadSource(vertexSource.data(), vertexSource.size(), fragmentSource.data(), fragmentSource.size());
    }
#endif
    // ------------------------------------------------------------------------
    bool loadSource(
        const char *vertexSource, size_t vertexSourceLength, const char *fragmentSource, size_t fragmentSourceLength) {

        const char *vShaderCode = vertexSource;
        const char *fShaderCode = fragmentSource;
        bool success = true;
        // 2. compile shaders
        do {
            unsigned int vertex{}, fragment{};
            // vertex shader
            vertex = glCreateShader(GL_VERTEX_SHADER);
            int vertexShaderSourceLength[] = {static_cast<int>(vertexSourceLength)};
            glShaderSource(vertex, 1, &vShaderCode, vertexShaderSourceLength);
            glCompileShader(vertex);
            if (!checkCompileErrors(vertex, "VERTEX")) {
                success = false;
                glDeleteShader(vertex);
                break;
            }
            // fragment Shader
            fragment = glCreateShader(GL_FRAGMENT_SHADER);
            int fragmentShaderSourceLength[] = {static_cast<int>(fragmentSourceLength)};
            glShaderSource(fragment, 1, &fShaderCode, fragmentShaderSourceLength);
            glCompileShader(fragment);
            if (!checkCompileErrors(fragment, "FRAGMENT")) {
                success = false;
                glDeleteShader(vertex);
                glDeleteShader(fragment);
                break;
            }
            // shader Program
            GLuint programId = glCreateProgram();
            glAttachShader(programId, vertex);
            glAttachShader(programId, fragment);
            glLinkProgram(programId);
            if (!checkCompileErrors(programId, "PROGRAM")) {
                success = false;
                glDeleteProgram(programId);
                break;
            }
            // delete the shaders as they're linked into our program now and no longer necessary
            glDeleteShader(vertex);
            glDeleteShader(fragment);
            this->ID = programId;
        } while (0);
        return success;
    }
    // constructor generates the shader on the fly
    // ------------------------------------------------------------------------
    bool loadFiles(const char *vertexPath, const char *fragmentPath) {
        // 1. retrieve the vertex/fragment source code from filePath
        std::string vertexCode;
        std::string fragmentCode;
        std::ifstream vShaderFile;
        std::ifstream fShaderFile;
        // ensure ifstream objects can throw exceptions:
        vShaderFile.exceptions(std::ifstream::failbit | std::ifstream::badbit);
        fShaderFile.exceptions(std::ifstream::failbit | std::ifstream::badbit);
        try {
            // open files
            vShaderFile.open(vertexPath);
            fShaderFile.open(fragmentPath);
            std::stringstream vShaderStream, fShaderStream;
            // read file's buffer contents into streams
            vShaderStream << vShaderFile.rdbuf();
            fShaderStream << fShaderFile.rdbuf();
            // close file handlers
            vShaderFile.close();
            fShaderFile.close();
            // convert stream into string
            vertexCode = vShaderStream.str();
            fragmentCode = fShaderStream.str();
        } catch (std::ifstream::failure &e) {
            std::cout << "ERROR::SHADER::FILE_NOT_SUCCESSFULLY_READ: " << e.what() << std::endl;
            return false;
        }
        return loadSource(vertexCode, fragmentCode);
    }
    // activate the shader
    // ------------------------------------------------------------------------
    void use() {
        glUseProgram(ID);
    }
    // deactivate the shader
    void release() {
        glUseProgram(0);
    }
    // utility uniform functions
    // ------------------------------------------------------------------------
    int uniformLocation(const std::string &name) const {
        return glGetUniformLocation(ID, name.c_str());
    }
    // ------------------------------------------------------------------------
    void setBool(const std::string &name, bool value) const {
        glUniform1i(glGetUniformLocation(ID, name.c_str()), (int)value);
    }
    // ------------------------------------------------------------------------
    void setInt(const std::string &name, int value) const {
        glUniform1i(glGetUniformLocation(ID, name.c_str()), value);
    }
    // ------------------------------------------------------------------------
    void setFloat(const std::string &name, float value) const {
        glUniform1f(glGetUniformLocation(ID, name.c_str()), value);
    }
    // ------------------------------------------------------------------------
    void setVec2(const std::string &name, const glm::vec2 &value) const {
        glUniform2fv(glGetUniformLocation(ID, name.c_str()), 1, &value[0]);
    }
    void setVec2(const std::string &name, float x, float y) const {
        glUniform2f(glGetUniformLocation(ID, name.c_str()), x, y);
    }
    // ------------------------------------------------------------------------
    void setVec3(const std::string &name, const glm::vec3 &value) const {
        glUniform3fv(glGetUniformLocation(ID, name.c_str()), 1, &value[0]);
    }
    void setVec3(const std::string &name, float x, float y, float z) const {
        glUniform3f(glGetUniformLocation(ID, name.c_str()), x, y, z);
    }
    // ------------------------------------------------------------------------
    void setVec4(const std::string &name, const glm::vec4 &value) const {
        glUniform4fv(glGetUniformLocation(ID, name.c_str()), 1, &value[0]);
    }
    void setVec4(const std::string &name, float x, float y, float z, float w) {
        glUniform4f(glGetUniformLocation(ID, name.c_str()), x, y, z, w);
    }
    // ------------------------------------------------------------------------
    void setMat2(const std::string &name, const glm::mat2 &mat) const {
        glUniformMatrix2fv(glGetUniformLocation(ID, name.c_str()), 1, GL_FALSE, &mat[0][0]);
    }
    // ------------------------------------------------------------------------
    void setMat3(const std::string &name, const glm::mat3 &mat) const {
        glUniformMatrix3fv(glGetUniformLocation(ID, name.c_str()), 1, GL_FALSE, &mat[0][0]);
    }
    // ------------------------------------------------------------------------
    void setMat4(const std::string &name, const glm::mat4 &mat) const {
        glUniformMatrix4fv(glGetUniformLocation(ID, name.c_str()), 1, GL_FALSE, &mat[0][0]);
    }
    ~Shader() {
        glDeleteProgram(ID);
    }

  private:
    // utility function for checking shader compilation/linking errors.
    // ------------------------------------------------------------------------
    static bool checkCompileErrors(GLuint shader, std::string type) {
        GLint success;
        GLchar infoLog[1024];
        if (type != "PROGRAM") {
            glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
            if (!success) {
                glGetShaderInfoLog(shader, 1024, NULL, infoLog);
                std::cout << "ERROR::SHADER_COMPILATION_ERROR of type: " << type << "\n"
                          << infoLog << "\n -- --------------------------------------------------- -- " << std::endl;
                return false;
            }
        } else {
            glGetProgramiv(shader, GL_LINK_STATUS, &success);
            if (!success) {
                glGetProgramInfoLog(shader, 1024, NULL, infoLog);
                std::cout << "ERROR::PROGRAM_LINKING_ERROR of type: " << type << "\n"
                          << infoLog << "\n -- --------------------------------------------------- -- " << std::endl;
                return false;
            }
        }
        return true;
    }
};
#endif
