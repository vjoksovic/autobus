#pragma once
#include <GL/glew.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <string>
#include <random>

int endProgram(std::string message);
unsigned int createShader(const char* vsSource, const char* fsSource);
unsigned loadImageToTexture(const char* filePath);
GLFWcursor* loadImageToCursor(const char* filePath);
int randomInt(int min, int max);
void preprocessTexture(unsigned& texture, const char* filepath);

void setMat4(GLuint prog, const char* name, const glm::mat4& m);
void setMat3(GLuint prog, const char* name, const glm::mat3& m);
void setMat3(GLuint prog, const char* name, const glm::mat4& m);
void setVec3(GLuint prog, const char* name, const glm::vec3& v);
void setVec4(GLuint prog, const char* name, const glm::vec4& v);
void setInt(GLuint prog, const char* name, int v);
void setFloat(GLuint prog, const char* name, float v);