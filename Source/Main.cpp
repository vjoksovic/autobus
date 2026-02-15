#include <GL/glew.h>
#include <GLFW/glfw3.h>
#include <cmath>
#include <vector>
#include <iostream>
#include <map>
#include <string>
#include <random>
#include <chrono>
#include <thread>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include "../Header/Util.h"
#include "../Header/ModelUtil.h"

unsigned bus;
unsigned doorClosed;
unsigned doorOpen;
unsigned control;

bool isOpen = true;
bool controlEntered = false;
bool controlOn = false;
// Podešavanje: testiranje dubine i uklanjanje naličja (backface culling) – podrazumevano kao ranije:
// - testiranje dubine UKLJUČENO
// - uklanjanje naličja ISKLJUČENO (da bi, između ostalog, put/road bio vidljiv)
bool depthTestEnabled = true;
bool cullFaceEnabled = false;

int travelers = 0;
int prevTravelers = 0;
int punishments = 0;
bool hasStopped = false;
const float guyEnterSpeed = 1.2f;  // how fast each guy walks in/out

struct PassengerSlot {
    float enterT = 0.0f;       // 0 = outside, 1 = inside (animates toward target)
    int modelIndex = 0;
    glm::vec3 outsideOffset = glm::vec3(0.0f, 0.0f, 0.0f);  // position along line outside bus
};
const int MAX_PASSENGER_SLOTS = 16;  // total passengers (including policeman)
std::vector<PassengerSlot> passengerSlots;

int screenWidth = 800;
int screenHeight = 800;
float position = 0.03f;
float speed = 0.0004f;

GLFWcursor* cursor;

enum BusState {
    MOVING,
    STOPPED_AT_STATION
};

unsigned int stationShader;
unsigned int busShader;
unsigned int textShader;
unsigned int lineShader;
unsigned int doorShader;
unsigned int controlShader;
unsigned int busModelShader;
unsigned int roadShader;
unsigned int roadTexture = 0;
unsigned int VAOroad = 0;
unsigned int VBOroad = 0;
unsigned int EBOroad = 0;
int roadIndexCount = 0;
std::vector<GLMesh> busMeshes;
std::vector<GLMesh> doorMeshes;
std::vector<GLMesh> steeringWheelMeshes;
std::vector<GLMesh> busStationMeshes;  // 3D model at spawn point (guys outside)
// All guy models (one mesh list per .glb); on passenger increase we pick one at random
std::vector<std::vector<GLMesh>> guyMeshesList;
std::vector<float> guyModelScales;  // custom scale per model (same index as guyMeshesList)
// Policeman: counts as one of 16 passengers; enters with K, leaves automatically at station (modelIndex == -1)
std::vector<GLMesh> policemanMeshes;
float policemanScale = 0.18f;
bool addedPolicemanThisFrame = false;
// 2D map size: scale with window for better scale, minimum 360 for readability
static int mapViewportSize() {
    int s = (screenWidth < screenHeight) ? screenWidth : screenHeight;
    int size = (int)(0.52f * (float)s);
    return size < 360 ? 360 : size;
}

BusState busState = MOVING;
float stopTimer = 0.0f;          
const float STOP_DURATION = 10.0f; 
float originalSpeed = speed;
float doorSlideOffset = 0.0f;       // 3D door slide in road direction (animated)
const float doorSlideLength = 0.72f; // slide distance = door length when open
const float doorSlideSpeed = 1.8f;   // how fast door opens/closes
float roadScrollTime = 0.0f;        // for road zoom while bus is moving (reset when leaving station)      

struct Character {
    unsigned int TextureID; 
    float SizeX, SizeY;     
    float BearingX, BearingY; 
    unsigned int Advance;   
};

std::map<char, Character> Characters;
unsigned int textVAO, textVBO;
unsigned int VAOcontrol, VBOcontrol, EBOcontrol;

void static manageTravelers(GLFWwindow* window, int button, int action, int mods) {
    if (isOpen) {
        if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_PRESS && travelers < MAX_PASSENGER_SLOTS)
            travelers++;
        if (button == GLFW_MOUSE_BUTTON_RIGHT && action == GLFW_PRESS && travelers > 0)
            travelers--;
    }
}

void static loadFont(const char* fontPath) {
    FT_Library ft;
    if (FT_Init_FreeType(&ft)) {
        std::cout << "Greška u inicijalizaciji FreeType\n";
        return;
    }

    FT_Face face;
    if (FT_New_Face(ft, fontPath, 0, &face)) {
        std::cout << "Greška u učitavanju fonta\n";
        return;
    }

    FT_Set_Pixel_Sizes(face, 0, 48); 

    glPixelStorei(GL_UNPACK_ALIGNMENT, 1); 

    for (unsigned char c = 0; c < 128; c++) {
        if (FT_Load_Char(face, c, FT_LOAD_RENDER)) continue;

        unsigned int texture;
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexImage2D(
            GL_TEXTURE_2D,
            0,
            GL_RED,
            face->glyph->bitmap.width,
            face->glyph->bitmap.rows,
            0,
            GL_RED,
            GL_UNSIGNED_BYTE,
            face->glyph->bitmap.buffer
        );

        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

        Character character = {
            texture,
            (float)face->glyph->bitmap.width,
            (float)face->glyph->bitmap.rows,
            (float)face->glyph->bitmap_left,
            (float)face->glyph->bitmap_top,
            static_cast<unsigned int>(face->glyph->advance.x)
        };
        Characters.insert(std::pair<char, Character>(c, character));
    }

    FT_Done_Face(face);
    FT_Done_FreeType(ft);

    glGenVertexArrays(1, &textVAO);
    glGenBuffers(1, &textVBO);
    glBindVertexArray(textVAO);
    glBindBuffer(GL_ARRAY_BUFFER, textVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(float) * 6 * 4, NULL, GL_DYNAMIC_DRAW);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 4 * sizeof(float), 0);
    glEnableVertexAttribArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindVertexArray(0);
}

void static callControl(GLFWwindow* window, int key, int scancode, int action, int mods) {
    if (key == GLFW_KEY_K && action == GLFW_PRESS && isOpen) {
        if (!controlEntered) {
            controlOn = !controlOn;
            controlEntered = true;
            if (controlOn && travelers < MAX_PASSENGER_SLOTS) {
                travelers++;  // policeman counts as passenger, enters with K
                addedPolicemanThisFrame = true;
            }
        }
    }
}
bool static isBusNear(float busX, float busY, const std::vector<float>& stations, float threshold = 0.06f)
{
    bool nearAnyStation = false;

    for (size_t i = 0; i < stations.size(); i += 2) {
        float sx = stations[i];
        float sy = stations[i + 1];

        float dx = busX - sx;
        float dy = busY - sy;

        if (dx * dx + dy * dy < threshold * threshold) {
            nearAnyStation = true;
            break;
        }
    }

    isOpen = nearAnyStation;

    return nearAnyStation;
}

void static updateBus(float busX, float busY, std::vector<float> stations, float& position, float deltaTime) {
    bool nearStation = isBusNear(busX, busY, stations, 0.06f);

    if (busState == MOVING) {
        if (nearStation && !hasStopped) {
            busState = STOPPED_AT_STATION;
            stopTimer = 0.0f;
            isOpen = true; // open door at station
            if (controlOn) {
                controlOn = false;
                controlEntered = false;
                if (travelers > 0)
                    punishments += randomInt(0, travelers - 1);
                if (travelers > 0) travelers--;  // policeman leaves automatically at station
            }
            hasStopped = true;
        }
        else {
            position += originalSpeed * deltaTime * 60.0f;
            if (position >= 1.0f) position -= 1.0f;
        }
    }
    else if (busState == STOPPED_AT_STATION) {
        stopTimer += deltaTime;
        if (stopTimer >= 10.0f) {
            busState = MOVING;
            isOpen = false; // close door when leaving station
            std::cout << "Autobus kreće sa stanice!" << std::endl;
        }
    }
    if (!nearStation) {
        hasStopped = false;
    }
}

float static catRom(float p0, float p1, float p2, float p3, float t)
{
    float t2 = t * t;
    float t3 = t2 * t;

    return 0.5f * ((2 * p1) +
        (-p0 + p2) * t +
        (2 * p0 - 5 * p1 + 4 * p2 - p3) * t2 +
        (-p0 + 3 * p1 - 3 * p2 + p3) * t3);
}

void formVAOs(float* curveVertices, size_t curveSize, unsigned int& VAOcurve,
    float* stationVertices, size_t stationSize, unsigned int& VAOstation,
    float* busVertices, size_t busSize, unsigned int& VAObus,
    unsigned int* busIndices, size_t indicesSize, unsigned int& EBObus,
    float* doorQuad, size_t doorSize, unsigned int& VAOdoor, unsigned int& EBOdoor,
    float* controlQuad, size_t controlSize, unsigned int& VAOcontrol, unsigned int& EBOcontrol) {

    // Curve VAO setup
    unsigned int VBOcurve;
    glGenVertexArrays(1, &VAOcurve);
    glGenBuffers(1, &VBOcurve);
    glBindVertexArray(VAOcurve);
    glBindBuffer(GL_ARRAY_BUFFER, VBOcurve);
    glBufferData(GL_ARRAY_BUFFER, curveSize, curveVertices, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)(2 * sizeof(float)));
    glEnableVertexAttribArray(1);

    // Station VAO setup
    unsigned int VBOstation;
    glGenVertexArrays(1, &VAOstation);
    glGenBuffers(1, &VBOstation);
    glBindVertexArray(VAOstation);
    glBindBuffer(GL_ARRAY_BUFFER, VBOstation);
    glBufferData(GL_ARRAY_BUFFER, stationSize, stationVertices, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)(2 * sizeof(float)));
    glEnableVertexAttribArray(1);

    // Bus VAO setup
    unsigned int VBObus;
    glGenVertexArrays(1, &VAObus);
    glGenBuffers(1, &VBObus);
    glGenBuffers(1, &EBObus);
    glBindVertexArray(VAObus);
    glBindBuffer(GL_ARRAY_BUFFER, VBObus);
    glBufferData(GL_ARRAY_BUFFER, busSize, busVertices, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, EBObus);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, indicesSize, busIndices, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)(2 * sizeof(float)));
    glEnableVertexAttribArray(1);

    // Door VAO setup
    unsigned int VBOdoor;
    unsigned int doorIdx[] = { 0, 1, 2, 0, 2, 3 };
    glGenVertexArrays(1, &VAOdoor);
    glGenBuffers(1, &VBOdoor);
    glGenBuffers(1, &EBOdoor);
    glBindVertexArray(VAOdoor);
    glBindBuffer(GL_ARRAY_BUFFER, VBOdoor);
    glBufferData(GL_ARRAY_BUFFER, doorSize, doorQuad, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, EBOdoor);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(doorIdx), doorIdx, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));
    glEnableVertexAttribArray(1);

    // Control VAO setup
    unsigned int VBOcontrol;
    unsigned int controlIdx[] = { 0, 1, 2, 0, 2, 3 };
    glGenVertexArrays(1, &VAOcontrol);
    glGenBuffers(1, &VBOcontrol);
    glGenBuffers(1, &EBOcontrol);
    glBindVertexArray(VAOcontrol);
    glBindBuffer(GL_ARRAY_BUFFER, VBOcontrol);
    glBufferData(GL_ARRAY_BUFFER, controlSize, controlQuad, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, EBOcontrol);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(controlIdx), controlIdx, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));
    glEnableVertexAttribArray(1);

    glBindVertexArray(0);
}

void static drawNumbers(unsigned int shader, std::string text, float x, float y, float scale, float colorR, float colorG, float colorB) {
    GLboolean depthTestEnabled = glIsEnabled(GL_DEPTH_TEST);
    glDisable(GL_DEPTH_TEST); 

    glUseProgram(shader);

    float projection[16] = {
        2.0f / screenWidth, 0.0f, 0.0f, 0.0f,
        0.0f, -2.0f / screenHeight, 0.0f, 0.0f, 
        0.0f, 0.0f, 1.0f, 0.0f,
        -1.0f, 1.0f, 0.0f, 1.0f 
    };
    glUniformMatrix4fv(glGetUniformLocation(shader, "projection"), 1, GL_FALSE, projection);

    glUniform3f(glGetUniformLocation(shader, "textColor"), colorR, colorG, colorB);
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(textVAO);

    for (auto c : text) {
        Character ch = Characters[c];

        float xpos = x + ch.BearingX * scale;
        float ypos = y - (ch.SizeY - ch.BearingY) * scale;

        float w = ch.SizeX * scale;
        float h = ch.SizeY * scale;

        float vertices[6][4] = {
            { xpos,     ypos + h,   0.0f, 1.0f },
            { xpos,     ypos,       0.0f, 0.0f },
            { xpos + w, ypos,       1.0f, 0.0f },

            { xpos,     ypos + h,   0.0f, 1.0f },
            { xpos + w, ypos,       1.0f, 0.0f },
            { xpos + w, ypos + h,   1.0f, 1.0f }
        };

        glBindTexture(GL_TEXTURE_2D, ch.TextureID);

        glBindBuffer(GL_ARRAY_BUFFER, textVBO);
        glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(vertices), vertices);
        glBindBuffer(GL_ARRAY_BUFFER, 0);

        glDrawArrays(GL_TRIANGLES, 0, 6);

        x += (ch.Advance >> 6) * scale;
    }

    glBindVertexArray(0);
    glBindTexture(GL_TEXTURE_2D, 0);

    if (depthTestEnabled) glEnable(GL_DEPTH_TEST);
}

void static drawText(unsigned int shader, std::string text, float x, float y, float scale, float colorR, float colorG, float colorB) {
    GLboolean depthTestEnabled = glIsEnabled(GL_DEPTH_TEST);
    glDisable(GL_DEPTH_TEST);

    glUseProgram(shader);

    float projection[16] = {
        2.0f / screenWidth, 0.0f, 0.0f, 0.0f,
        0.0f, -2.0f / screenHeight, 0.0f, 0.0f, 
        0.0f, 0.0f, 1.0f, 0.0f,
        -1.0f, 1.0f, 0.0f, 1.0f 
    };
    glUniformMatrix4fv(glGetUniformLocation(shader, "projection"), 1, GL_FALSE, projection);

    glUniform3f(glGetUniformLocation(shader, "textColor"), colorR, colorG, colorB);
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(textVAO);

    for (auto c : text) {
        Character ch = Characters[c];

        float xpos = x + ch.BearingX * scale;
        float ypos = y - (ch.BearingY * scale);

        float w = ch.SizeX * scale;
        float h = ch.SizeY * scale;

        float vertices[6][4] = {
            { xpos,     ypos + h,   0.0f, 1.0f },
            { xpos,     ypos,       0.0f, 0.0f },
            { xpos + w, ypos,       1.0f, 0.0f },

            { xpos,     ypos + h,   0.0f, 1.0f },
            { xpos + w, ypos,       1.0f, 0.0f },
            { xpos + w, ypos + h,   1.0f, 1.0f }
        };

        glBindTexture(GL_TEXTURE_2D, ch.TextureID);

        glBindBuffer(GL_ARRAY_BUFFER, textVBO);
        glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(vertices), vertices);
        glBindBuffer(GL_ARRAY_BUFFER, 0);

        glDrawArrays(GL_TRIANGLES, 0, 6);

        x += (ch.Advance >> 6) * scale;
    }

    glBindVertexArray(0);
    glBindTexture(GL_TEXTURE_2D, 0);

    if (depthTestEnabled) glEnable(GL_DEPTH_TEST);
}

std::vector<float> static drawStations(unsigned int stationShader, unsigned int textShader,
    unsigned int VAOstation, int numStations, float* points, float* stationVertices) {

    glEnable(GL_PROGRAM_POINT_SIZE);

    std::vector<float> stationPositions;
    stationPositions.reserve(numStations * 2);

    glUseProgram(stationShader);
    float intensity = 0.7f + 0.3f * sin(0.008f * 6.28318f);
    glUniform3f(glGetUniformLocation(stationShader, "uColor"), intensity, 0.0f, 0.0f);
    glPointSize(80.0f);
    glBindVertexArray(VAOstation);
    glDrawArrays(GL_POINTS, 0, numStations);

    for (int i = 0; i < numStations; i++) {
        float ndcX = points[i * 2];
        float ndcY = points[i * 2 + 1];
        float pixelX = (ndcX + 1.0f) * 0.5f * screenWidth - 12.0f;
        float pixelY = (1.0f - ndcY) * 0.5f * screenHeight - 12.0f; 
        drawNumbers(textShader, std::to_string(i), pixelX, pixelY, 0.6f, 1.0f, 1.0f, 1.0f);

        stationPositions.push_back(ndcX);
        stationPositions.push_back(ndcY);
    }

    return stationPositions;
}

void static drawCurve(unsigned int stationShader, unsigned int VAOcurve, int curvePoints) {
    glUseProgram(stationShader);
    glLineWidth(6.0f);          
    glEnable(GL_LINE_SMOOTH);    
    glBindVertexArray(VAOcurve);
    glDrawArrays(GL_LINE_LOOP, 0, curvePoints);
}

void static drawBus(unsigned int busShader, unsigned int VAObus, unsigned int busTexture,
    std::vector<float>& curve, int curvePoints, float& position,
    std::vector<float> stations, float deltaTime)
{
    float floatIndex = position * curvePoints;
    int i0 = (int)floatIndex % curvePoints;
    int i1 = (i0 + 1) % curvePoints;
    float t = floatIndex - (int)floatIndex;
    float busX = curve[i0 * 6] + t * (curve[i1 * 6] - curve[i0 * 6]);
    float busY = curve[i0 * 6 + 1] + t * (curve[i1 * 6 + 1] - curve[i0 * 6 + 1]);

	updateBus(busX, busY, stations, position, deltaTime);

    glUseProgram(busShader);
    glUniform2f(glGetUniformLocation(busShader, "uPos"), busX, busY);
    glUniform1f(glGetUniformLocation(busShader, "uB"), 0.0f);
    glUniform1f(glGetUniformLocation(busShader, "uA"), 0.0f);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, busTexture);
    glUniform1i(glGetUniformLocation(busShader, "uTex0"), 0);
    glBindVertexArray(VAObus);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
}

// Draw 2D door in current viewport. vpWidth/vpHeight = viewport size (for ortho); doorX,Y, doorW,H = position and size in viewport pixels.
void static drawDoor(unsigned int doorShader, unsigned int VAOdoor, bool isOpen,
    int vpWidth, int vpHeight, float doorX, float doorY, float doorWidth, float doorHeight)
{
    GLint lastProgram = 0;
    GLint lastVAO = 0;
    GLint lastTexture = 0;
    GLint lastViewport[4] = {0, 0, 0, 0};
    GLboolean depthTestWasEnabled = glIsEnabled(GL_DEPTH_TEST);

    glGetIntegerv(GL_CURRENT_PROGRAM, &lastProgram);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &lastVAO);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &lastTexture);
    glGetIntegerv(GL_VIEWPORT, lastViewport);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    glUseProgram(doorShader);

    float ortho[16] = {
        2.0f / (float)vpWidth, 0.0f,                       0.0f, 0.0f,
        0.0f,                 2.0f / (float)vpHeight,     0.0f, 0.0f,
        0.0f,                 0.0f,                       1.0f, 0.0f,
        -1.0f + 2.0f * doorX / (float)vpWidth,
        -1.0f + 2.0f * doorY / (float)vpHeight,
        0.0f, 1.0f
    };

    GLint projLoc = glGetUniformLocation(doorShader, "projection");
    if (projLoc != -1)
        glUniformMatrix4fv(projLoc, 1, GL_FALSE, ortho);

    GLint scaleLoc = glGetUniformLocation(doorShader, "scale");
    if (scaleLoc != -1)
        glUniform2f(scaleLoc, doorWidth, doorHeight);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, isOpen ? doorOpen : doorClosed);

    GLint texLoc = glGetUniformLocation(doorShader, "tex");
    if (texLoc != -1)
        glUniform1i(texLoc, 0);

    glBindVertexArray(VAOdoor);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);

    glUseProgram(lastProgram);
    glBindVertexArray(lastVAO);
    glBindTexture(GL_TEXTURE_2D, lastTexture);
    glViewport(lastViewport[0], lastViewport[1], lastViewport[2], lastViewport[3]);

    if (depthTestWasEnabled)
        glEnable(GL_DEPTH_TEST);
    else
        glDisable(GL_DEPTH_TEST);
}

void static drawControl(unsigned int controlShader)
{
    GLint lastProgram, lastVAO, lastTexture, lastViewport[4];
    GLboolean depthWasEnabled = glIsEnabled(GL_DEPTH_TEST);
    glGetIntegerv(GL_CURRENT_PROGRAM, &lastProgram);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &lastVAO);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &lastTexture);
    glGetIntegerv(GL_VIEWPORT, lastViewport);

    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    glUseProgram(controlShader);

    const float controlWidth = 200.0f;
    const float controlHeight = 200.0f;
    const float controlX = 100.0f;
    const float controlY = screenHeight - controlHeight - 24.0f;  

    float ortho[16] = {
        2.0f / screenWidth, 0.0f,               0.0f, 0.0f,
        0.0f,               2.0f / screenHeight, 0.0f, 0.0f,
        0.0f,               0.0f,               1.0f, 0.0f,
        -1.0f + 2.0f * controlX / screenWidth,
        -1.0f + 2.0f * controlY / screenHeight,
        0.0f, 1.0f
    };

    GLint projLoc = glGetUniformLocation(controlShader, "projection");
    if (projLoc != -1)
        glUniformMatrix4fv(projLoc, 1, GL_FALSE, ortho);

    GLint scaleLoc = glGetUniformLocation(controlShader, "scale");
    if (scaleLoc != -1)
        glUniform2f(scaleLoc, controlWidth, controlHeight);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, control);

    GLint texLoc = glGetUniformLocation(controlShader, "tex");
    if (texLoc != -1)
        glUniform1i(texLoc, 0);

    glBindVertexArray(VAOcontrol);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);

    glUseProgram(lastProgram);
    glBindVertexArray(lastVAO);
    glBindTexture(GL_TEXTURE_2D, lastTexture);
    glViewport(lastViewport[0], lastViewport[1], lastViewport[2], lastViewport[3]);
    if (depthWasEnabled) glEnable(GL_DEPTH_TEST);
}

void static setup() {
    preprocessTexture(bus, "./Resources/bus.png");
    preprocessTexture(doorClosed, "./Resources/door_closed.png");
    preprocessTexture(doorOpen, "./Resources/door_open.png");
    preprocessTexture(control, "./Resources/control.png");
    loadFont("./Resources/ARIAL.TTF");

    stationShader = createShader("station.vert", "station.frag");
    busShader = createShader("bus.vert", "bus.frag");
    textShader = createShader("text.vert", "text.frag");
    lineShader = createShader("line.vert", "line.frag");
    doorShader = createShader("door.vert", "door.frag");
    controlShader = createShader("control.vert", "control.frag");
    busModelShader = createShader("model.vert", "model.frag");
    roadShader = createShader("road.vert", "road.frag");

    roadTexture = loadImageToTexture("./Resources/road.jpg");
    if (roadTexture != 0) {
        glBindTexture(GL_TEXTURE_2D, roadTexture);
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glBindTexture(GL_TEXTURE_2D, 0);
    }

    try {
        std::vector<MeshData> busMeshData = loadGLB("./Resources/destroyed_bus_01.glb");
        for (const auto& md : busMeshData)
            busMeshes.push_back(uploadMesh(md));
    }
    catch (const std::exception& e) {
        std::cerr << "Ucitavanje bus modela: " << e.what() << std::endl;
    }
    try {
        std::vector<MeshData> doorMeshData = loadGLB("./Resources/metal_door.glb");
        for (const auto& md : doorMeshData)
            doorMeshes.push_back(uploadMesh(md));
    }
    catch (const std::exception& e) {
        std::cerr << "Ucitavanje metal door modela: " << e.what() << std::endl;
    }
    try {
        std::vector<MeshData> wheelMeshData = loadGLB("./Resources/the_adam_lz_steering_wheel.glb");
        for (const auto& md : wheelMeshData)
            steeringWheelMeshes.push_back(uploadMesh(md));
    }
    catch (const std::exception& e) {
        std::cerr << "Ucitavanje steering wheel modela: " << e.what() << std::endl;
    }
    try {
        std::vector<MeshData> stationMeshData = loadGLB("./Resources/bus_station.glb");
        for (const auto& md : stationMeshData)
            busStationMeshes.push_back(uploadMesh(md));
    }
    catch (const std::exception& e) {
        std::cerr << "Ucitavanje bus station modela: " << e.what() << std::endl;
    }
    // Load all guy models for randomised passenger; each has a custom scale (uncomment to enable)
    struct GuyModelEntry { const char* path; float scale; };
    const GuyModelEntry guyModelEntries[] = {
        { "./Resources/cyberpunk_guy.glb",  0.18f },
        { "./Resources/diver_guy.glb",      0.0025f },
        { "./Resources/knight_guy.glb",    0.02f },
        { "./Resources/lil_guy.glb",       0.0009f },
        { "./Resources/robocop_guyd.glb",  18.00f },
        { "./Resources/soldier_guy.glb",   0.18f },
        { "./Resources/young_guy.glb",     0.17f },
        { "./Resources/monster_guy.glb",   8.00f },
        { "./Resources/tattoo_guy.glb",   0.15f },
        { "./Resources/doll_guy.glb",  0.8f },
        { "./Resources/messi_guy.glb",  0.08f },
        { "./Resources/barcelona_guy.glb",  0.2f },
        { "./Resources/ronaldo_guy.glb",  0.16f },
        { "./Resources/portugal_guy.glb",  0.18f },
        { "./Resources/sponge_bob.glb",  0.08f },
    };
    for (const auto& entry : guyModelEntries) {
        try {
            std::vector<MeshData> meshData = loadGLB(entry.path);
            std::vector<GLMesh> meshes;
            for (const auto& md : meshData)
                meshes.push_back(uploadMesh(md));
            if (!meshes.empty()) {
                guyMeshesList.push_back(std::move(meshes));
                guyModelScales.push_back(entry.scale);
            }
        }
        catch (const std::exception& e) {
            std::cerr << "Ucitavanje guy modela " << entry.path << ": " << e.what() << std::endl;
        }
    }
    // Load policeman model (enters on K, does not count as passenger)
    try {
        std::vector<MeshData> policemanData = loadGLB("./Resources/policeman.glb");
        for (const auto& md : policemanData)
            policemanMeshes.push_back(uploadMesh(md));
    }
    catch (const std::exception& e) {
        std::cerr << "Ucitavanje policeman modela: " << e.what() << std::endl;
    }
    // All passengers share the same spawn point outside
    passengerSlots.resize(MAX_PASSENGER_SLOTS);
    for (int i = 0; i < MAX_PASSENGER_SLOTS; ++i)
        passengerSlots[i].outsideOffset = glm::vec3(0.0f, 0.0f, 0.0f);
}

int main()
{
    glfwInit();
    glEnable(GL_LINE_SMOOTH);
    glHint(GL_LINE_SMOOTH_HINT, GL_NICEST);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    GLFWmonitor* monitor = glfwGetPrimaryMonitor();
    const GLFWvidmode* mode = glfwGetVideoMode(monitor);
    screenWidth = mode->width;
    screenHeight = mode->height;
    GLFWwindow* window = glfwCreateWindow(screenWidth, screenHeight, "Autobus", monitor, NULL);
    if (window == NULL) {
        std::cout << "GRESKA: Prozor nije kreiran!" << std::endl;
        glfwTerminate();
        return -1;
    }
    glfwMakeContextCurrent(window);

    glfwSetMouseButtonCallback(window, manageTravelers);
    glfwSetKeyCallback(window, callControl);

    cursor = loadImageToCursor("Resources/cursor.png");
    glfwSetCursor(window, cursor);

    if (glewInit() != GLEW_OK) {
        std::cout << "GRESKA: GLEW init failed!" << std::endl;
        glfwTerminate();
        return -1;
    }

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    setup();

    float points[20] = {
        -0.15f,  0.80f,
         0.20f,  0.75f,
         0.55f,  0.55f,
         0.70f,  0.20f,
         0.55f, -0.25f,
         0.30f, -0.55f,
        -0.05f, -0.65f,
        -0.45f, -0.55f,
        -0.70f, -0.15f,
        -0.60f,  0.40f
    };

    std::vector<float> curve;
    const int N = 10;
    const int SEG = 30;
    float intensity = 0.7f + 0.3f * sin((0.008f-1) * 6.28318f);

    for (int i = 0; i < N; i++) {
        int i0 = (i - 1 + N) % N;
        int i1 = i;
        int i2 = (i + 1) % N;
        int i3 = (i + 2) % N;

        float x0 = points[i0 * 2], y0 = points[i0 * 2 + 1];
        float x1 = points[i1 * 2], y1 = points[i1 * 2 + 1];
        float x2 = points[i2 * 2], y2 = points[i2 * 2 + 1];
        float x3 = points[i3 * 2], y3 = points[i3 * 2 + 1];

        for (int s = 0; s < SEG; s++) {
            float t = (float)s / (float)SEG;
            float x = catRom(x0, x1, x2, x3, t);
            float y = catRom(y0, y1, y2, y3, t);
            curve.push_back(x);
            curve.push_back(y);
            curve.push_back(intensity); 
            curve.push_back(0.0f); 
            curve.push_back(0.0f); 
            curve.push_back(1.0f); 
        }
    }

    int curvePoints = curve.size() / 6; 
    float stationsWithColor[60]; 
    for (int i = 0; i < N; i++) {
        stationsWithColor[i * 6 + 0] = points[i * 2];    
        stationsWithColor[i * 6 + 1] = points[i * 2 + 1]; 
        stationsWithColor[i * 6 + 2] = intensity; 
        stationsWithColor[i * 6 + 3] = 0.0f; 
        stationsWithColor[i * 6 + 4] = 0.0f; 
        stationsWithColor[i * 6 + 5] = 1.0f; 
    }


    float busVertices[] = {
    -0.08f, -0.1f,   0.0f, 0.0f,   0.0f, 1.0f,
     0.08f, -0.1f,   1.0f, 0.0f,   0.0f, 1.0f,
     0.08f,  0.1f,   1.0f, 1.0f,   0.0f, 1.0f,
    -0.08f,  0.1f,   0.0f, 1.0f,   0.0f, 1.0f
    };

    unsigned int busIndices[] = {
        0, 1, 2,
        2, 3, 0
    };

    unsigned int doorIdx[] = { 0,1,2, 0,2,3 };

    float doorQuad[] = {
    0.0f,        0.15f,   0.0f, 1.0f,
    0.15f,       0.15f,   1.0f, 1.0f,
    0.15f,       0.0f,    1.0f, 0.0f,
    0.0f,        0.0f,    0.0f, 0.0f
    };

    float controlQuad[] = {
        0.0f, 1.0f,  0.0f, 1.0f,
        1.0f, 1.0f,  1.0f, 1.0f,
        1.0f, 0.0f,  1.0f, 0.0f,
        0.0f, 0.0f,  0.0f, 0.0f
    };

    unsigned int VAOcurve, VAOstation, VAObus, EBObus;
    unsigned int VAOdoor, EBOdoor, VBOdoor;
    unsigned int EBOcontrol; 

    formVAOs(curve.data(), curve.size() * sizeof(float), VAOcurve,
        stationsWithColor, sizeof(stationsWithColor), VAOstation,
        busVertices, sizeof(busVertices), VAObus,
        busIndices, sizeof(busIndices), EBObus,
        doorQuad, sizeof(doorQuad), VAOdoor, EBOdoor,
        controlQuad, sizeof(controlQuad), VAOcontrol, EBOcontrol);

    // Semicircle road (half cylinder) so image visible when camera pans 90 left/right
    const float roadR = 160.0f;   // radius from camera
    const float roadH = 150.0f;   // half height (y)
    const int roadSegments = 48;   // smooth half circle
    const int roadNumVerts = (roadSegments + 1) * 2;
    const int roadNumIndices = roadSegments * 6;
    std::vector<float> roadVerts;
    roadVerts.reserve(roadNumVerts * 5);
    const float angleHalf = 2.1f; // arc width (radians)
    for (int i = 0; i <= roadSegments; ++i) {
        float t = (float)i / (float)roadSegments;
        float angle = -angleHalf + t * (2.0f * angleHalf);
        float x = -roadR * cosf(angle);
        float z = roadR * sinf(angle);
        float u = t;
        for (int j = 0; j < 2; ++j) {
            float y = (j == 0) ? -roadH : roadH;
            float v = (float)j;
            roadVerts.push_back(x);
            roadVerts.push_back(y);
            roadVerts.push_back(z);
            roadVerts.push_back(u);
            roadVerts.push_back(v);
        }
    }
    std::vector<unsigned int> roadIndices;
    roadIndices.reserve(roadNumIndices);
    for (int i = 0; i < roadSegments; ++i) {
        int a = i * 2, b = (i + 1) * 2;
        roadIndices.push_back(a);
        roadIndices.push_back(b);
        roadIndices.push_back(b + 1);
        roadIndices.push_back(a);
        roadIndices.push_back(b + 1);
        roadIndices.push_back(a + 1);
    }
    roadIndexCount = (int)roadIndices.size();
    glGenVertexArrays(1, &VAOroad);
    glGenBuffers(1, &VBOroad);
    glGenBuffers(1, &EBOroad);
    glBindVertexArray(VAOroad);
    glBindBuffer(GL_ARRAY_BUFFER, VBOroad);
    glBufferData(GL_ARRAY_BUFFER, roadVerts.size() * sizeof(float), roadVerts.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, EBOroad);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, roadIndices.size() * sizeof(unsigned int), roadIndices.data(), GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(1);
    glBindVertexArray(0);

    glClearColor(0.3f, 0.5f, 0.8f, 1.0f);
    if (depthTestEnabled) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    if (cullFaceEnabled) { glEnable(GL_CULL_FACE); glCullFace(GL_BACK); } else glDisable(GL_CULL_FACE);
    float lastTime = glfwGetTime();

    const float driverYawInitial = -1.4f;
    const float driverYawHalfRange = 1.57079633f;
    const float driverYawMin = driverYawInitial - driverYawHalfRange;
    const float driverYawMax = driverYawInitial + driverYawHalfRange;
    const float driverPitchHalfRange = 0.2f;
    const float driverPitchMin = -driverPitchHalfRange;
    const float driverPitchMax = driverPitchHalfRange;
    const float mouseSensitivity = 0.002f;  // camera look with mouse
    const float driverLookDistance = 3.0f;
    float driverYaw = driverYawInitial;
    float driverPitch = 0.0f;
    double lastMouseX = 0.0, lastMouseY = 0.0;
    bool mouseInitialized = false;
    glm::vec3 driverCameraPos(-2.36f, 0.75f, 0.38f);
    glm::vec3 lightDir(0.3f, -0.5f, -0.4f);
    glm::vec3 lightColor(1.0f, 0.95f, 0.9f);
    // Interior light above/near steering wheel so wheel is lit (wheel at ~(-2.6, 0.69, 0.38))
    glm::vec3 interiorLightPos(-2.35f, 1.0f, 0.35f);
    glm::vec3 interiorLightColor(1.0f, 0.98f, 0.92f);
    float interiorLightIntensity = 2.2f;

    bool overviewCamera = false;
    bool xKeyWasDown = false;
    bool tKeyWasDown = false;
    bool fKeyWasDown = false;
    // Overview: camera far outside bus to see whole scene (toggle with X)
    const glm::vec3 overviewCamPos(-12.0f, 6.0f, 3.0f);
    const glm::vec3 overviewLookAt(-1.0f, 0.2f, 0.0f);

    while (!glfwWindowShouldClose(window)) {
        if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS)
            break;

        // X: toggle overview camera (far outside bus)
        {
            bool xDown = (glfwGetKey(window, GLFW_KEY_X) == GLFW_PRESS);
            if (xDown && !xKeyWasDown)
                overviewCamera = !overviewCamera;
            xKeyWasDown = xDown;
        }
        // T: uključi/isključi testiranje dubine
        {
            bool tDown = (glfwGetKey(window, GLFW_KEY_T) == GLFW_PRESS);
            if (tDown && !tKeyWasDown) {
                depthTestEnabled = !depthTestEnabled;
                if (depthTestEnabled) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
            }
            tKeyWasDown = tDown;
        }
        // F: uključi/isključi uklanjanje naličja (backface culling)
        {
            bool fDown = (glfwGetKey(window, GLFW_KEY_F) == GLFW_PRESS);
            if (fDown && !fKeyWasDown) {
                cullFaceEnabled = !cullFaceEnabled;
                if (cullFaceEnabled) { glEnable(GL_CULL_FACE); glCullFace(GL_BACK); } else glDisable(GL_CULL_FACE);
            }
            fKeyWasDown = fDown;
        }

        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        float currentTime = glfwGetTime();
        float deltaTime = currentTime - lastTime;
        lastTime = currentTime;

        if (busState == MOVING)
            roadScrollTime += deltaTime;
        // roadScrollTime unchanged when STOPPED -> road zoom stops

        float doorSlideTarget = isOpen ? doorSlideLength : 0.0f;
        float doorSlideDelta = doorSlideSpeed * deltaTime;
        if (doorSlideOffset < doorSlideTarget) {
            doorSlideOffset = (doorSlideOffset + doorSlideDelta >= doorSlideTarget) ? doorSlideTarget : doorSlideOffset + doorSlideDelta;
        } else if (doorSlideOffset > doorSlideTarget) {
            doorSlideOffset = (doorSlideOffset - doorSlideDelta <= doorSlideTarget) ? doorSlideTarget : doorSlideOffset - doorSlideDelta;
        }

        if (addedPolicemanThisFrame) {
            int idx = travelers - 1;
            if (idx >= 0 && idx < (int)passengerSlots.size())
                passengerSlots[idx].modelIndex = -1;  // -1 = policeman
            prevTravelers = travelers;
            addedPolicemanThisFrame = false;
        }
        // Each passenger slot animates toward target: slot i target = (i < travelers) ? 1 : 0
        if (travelers > prevTravelers && !guyMeshesList.empty()) {
            static std::mt19937 gen(static_cast<unsigned>(std::random_device{}()));
            int idx = travelers - 1;
            if (idx >= 0 && idx < (int)passengerSlots.size()) {
                int numModels = (int)guyMeshesList.size();
                std::vector<int> inUse;
                for (int j = 0; j < idx; ++j)
                    if (passengerSlots[j].modelIndex >= 0) inUse.push_back(passengerSlots[j].modelIndex);
                std::vector<int> available;
                for (int m = 0; m < numModels; ++m) {
                    bool used = false;
                    for (int u : inUse) if (u == m) { used = true; break; }
                    if (!used) available.push_back(m);
                }
                if (available.empty())
                    available.push_back(0);  // allow reuse if more travelers than models
                passengerSlots[idx].modelIndex = available[std::uniform_int_distribution<int>(0, (int)available.size() - 1)(gen)];
            }
        }
        prevTravelers = travelers;
        float guyDelta = guyEnterSpeed * deltaTime;
        for (int i = 0; i < (int)passengerSlots.size(); ++i) {
            float target = (i < travelers) ? 1.0f : 0.0f;
            float& enterT = passengerSlots[i].enterT;
            if (enterT < target)
                enterT = (enterT + guyDelta >= target) ? target : enterT + guyDelta;
            else if (enterT > target)
                enterT = (enterT - guyDelta <= target) ? target : enterT - guyDelta;
        }
        // Truckanje: very subtle Y shake when bus is moving
        float shakeY = (busState == MOVING) ? (0.003f * sinf(currentTime * 16.0f)) : 0.0f;

        // Camera look with mouse (driver view only; overview uses fixed camera)
        {
            double mx, my;
            glfwGetCursorPos(window, &mx, &my);
            if (!mouseInitialized) {
                lastMouseX = mx;
                lastMouseY = my;
                mouseInitialized = true;
            }
            if (!overviewCamera) {
                driverYaw += (float)(mx - lastMouseX) * mouseSensitivity;
                driverPitch -= (float)(my - lastMouseY) * mouseSensitivity;
                if (driverYaw < driverYawMin) driverYaw = driverYawMin;
                if (driverYaw > driverYawMax) driverYaw = driverYawMax;
                if (driverPitch < driverPitchMin) driverPitch = driverPitchMin;
                if (driverPitch > driverPitchMax) driverPitch = driverPitchMax;
            }
            lastMouseX = mx;
            lastMouseY = my;
        }

        float cp = cosf(driverPitch);
        float sp = sinf(driverPitch);
        glm::vec3 forward(sinf(driverYaw) * cp, sp, -cosf(driverYaw) * cp);
        glm::vec3 up(0.0f, 1.0f, 0.0f);
        glm::vec3 driverLookAt = driverCameraPos + forward * driverLookDistance;
        glm::vec3 camPos = driverCameraPos + glm::vec3(0.0f, shakeY, 0.0f);
        glm::vec3 lookAt = driverLookAt + glm::vec3(0.0f, shakeY, 0.0f);
        if (overviewCamera) {
            camPos = overviewCamPos;
            lookAt = overviewLookAt;
        }

        const float wheelOffsetInFront = 0.24f;
        const float doorOffsetToRight = -1.14f;
        const float wheelScale = 0.3f;
        const float doorScale = 0.74f;

        glm::vec3 wheelPos = driverCameraPos + glm::vec3(-wheelOffsetInFront, -0.06f, -0.002f);
        glm::vec3 doorPos = driverCameraPos + glm::vec3(-0.18f, -0.2f, doorOffsetToRight);

        glViewport(0, 0, screenWidth, screenHeight);
        if (!busMeshes.empty() || !doorMeshes.empty() || !steeringWheelMeshes.empty() || !busStationMeshes.empty() || !guyMeshesList.empty() || !policemanMeshes.empty() || roadTexture != 0) {
            glm::mat4 proj = glm::perspective(glm::radians(60.0f), (float)screenWidth / (float)screenHeight, 0.1f, 200.0f);
            glm::mat4 view = glm::lookAt(camPos, lookAt, up);

            if (roadTexture != 0 && VAOroad != 0) {
                glUseProgram(roadShader);
                glm::mat4 roadModel(1.0f);
                glm::mat4 roadMVP = proj * view * roadModel;
                glUniformMatrix4fv(glGetUniformLocation(roadShader, "MVP"), 1, GL_FALSE, glm::value_ptr(roadMVP));
                float roadZoom = 1.0f - 0.04f * std::fmin(1.0f, roadScrollTime * 0.12f); // slightly bigger when moving; stays when stopped (faster zoom)
                glUniform1f(glGetUniformLocation(roadShader, "uRoadZoom"), roadZoom);
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, roadTexture);
                glUniform1i(glGetUniformLocation(roadShader, "tex"), 0);
                glBindVertexArray(VAOroad);
                glDrawElements(GL_TRIANGLES, roadIndexCount, GL_UNSIGNED_INT, 0);
                glBindVertexArray(0);
            }

            if (!busMeshes.empty()) {
                glm::mat4 busModel = glm::scale(glm::mat4(1.0f), glm::vec3(0.4f));
                drawBusModel(busModelShader, busMeshes, proj, view, busModel, lightDir, lightColor, camPos, interiorLightPos, interiorLightColor, interiorLightIntensity);
            }

            if (!steeringWheelMeshes.empty()) {
                float wheelWobble = (busState == MOVING) ? (0.1f * sinf(currentTime * 8.0f)) : 0.0f; // only left-right turn (steering), no vertical
                glm::mat4 wheelModel = glm::translate(glm::mat4(1.0f), wheelPos);
                wheelModel = glm::rotate(wheelModel, -1.57079633f, glm::vec3(0.0f, 1.0f, 0.0f));
                wheelModel = glm::rotate(wheelModel, wheelWobble, glm::vec3(0.0f, 1.0f, 0.0f)); // Y only: rim turns left/right
                wheelModel = glm::scale(wheelModel, glm::vec3(wheelScale));
                drawBusModel(busModelShader, steeringWheelMeshes, proj, view, wheelModel, lightDir, lightColor, camPos, interiorLightPos, interiorLightColor, interiorLightIntensity);
            }

            if (!doorMeshes.empty()) {
                glm::mat4 doorModel = glm::translate(glm::mat4(1.0f), doorPos);
                doorModel = glm::rotate(doorModel, 1.57079633f, glm::vec3(0.0f, 1.0f, 0.0f));
                doorModel = glm::translate(doorModel, glm::vec3(0.0f, 0.0f, doorSlideOffset)); // slide 90° to road direction (Z)
                doorModel = glm::scale(doorModel, glm::vec3(doorScale));
                drawBusModel(busModelShader, doorMeshes, proj, view, doorModel, lightDir, lightColor, camPos, interiorLightPos, interiorLightColor, interiorLightIntensity);
            }

            // Bus station at spawn point (further from bus, rotated 90° right, lower on Y)
            if (!busStationMeshes.empty()) {
                const float stationZ = -1.2f;   // further from bus than guy spawn
                const float stationY = -0.45f;  // more down
                glm::vec3 stationPos = doorPos + glm::vec3(-0.1f, stationY, stationZ);
                const float stationScale = 0.35f;
                glm::mat4 stationModel = glm::translate(glm::mat4(1.0f), stationPos);
                stationModel = glm::rotate(stationModel, 0.0f, glm::vec3(0.0f, 1.0f, 0.0f)); // 90° right
                stationModel = glm::scale(stationModel, glm::vec3(stationScale));
                drawBusModel(busModelShader, busStationMeshes, proj, view, stationModel, lightDir, lightColor, camPos, interiorLightPos, interiorLightColor, interiorLightIntensity);
            }

            // Shared path constants (same animation for all slots)
            const float guyOutsideZ = -0.65f;
            glm::vec3 guyJustInside = driverCameraPos + glm::vec3(-0.05f, -0.22f, -0.28f);  // just past door, a bit more forward
            const float yawFacingBus = -0.1f;
            const float turnLeft90 = 1.57079633f;
            const float turn180 = 3.14159265f;
            const float yawAfterTurn = yawFacingBus + turnLeft90;
            const float stepForward = 0.35f;
            glm::vec3 guyFurtherInside = guyJustInside + stepForward * glm::vec3(std::sin(yawAfterTurn), 0.0f, -std::cos(yawAfterTurn));
            const float phase1Duration = 0.4f;
            const float phase2Duration = 0.3f;

            for (int i = 0; i < (int)passengerSlots.size(); ++i) {
                bool slotActive = (i < travelers) || (passengerSlots[i].enterT > 0.0001f);
                if (!slotActive) continue;
                const PassengerSlot& slot = passengerSlots[i];
                bool isPoliceman = (slot.modelIndex == -1);
                bool validGuy = !isPoliceman && slot.modelIndex >= 0 && slot.modelIndex < (int)guyMeshesList.size() && !guyMeshesList[slot.modelIndex].empty();
                if (!isPoliceman && !validGuy) continue;
                const std::vector<GLMesh>& guyMeshes = isPoliceman ? policemanMeshes : guyMeshesList[slot.modelIndex];
                if (guyMeshes.empty()) continue;

                glm::vec3 guyOutsidePos = doorPos + glm::vec3(0.0f, 0.0f, guyOutsideZ) + slot.outsideOffset;
                float distEnter = glm::length(guyJustInside - guyOutsidePos);
                float phase3Duration = (distEnter > 0.0001f) ? (phase1Duration * stepForward / distEnter) : 0.3f;
                if (phase3Duration > 0.3f) phase3Duration = 0.3f;
                float phase3End = phase1Duration + phase2Duration + phase3Duration;

                float enterT = slot.enterT;
                glm::vec3 guyPos;
                float guyYaw;

                if (enterT <= phase1Duration) {
                    float t1 = enterT / phase1Duration;
                    guyPos = glm::mix(guyOutsidePos, guyJustInside, t1);
                    guyYaw = yawFacingBus;
                }
                else if (enterT <= phase1Duration + phase2Duration) {
                    guyPos = guyJustInside;
                    float turnT = (enterT - phase1Duration) / phase2Duration;
                    guyYaw = yawFacingBus + turnT * turnLeft90;
                }
                else if (enterT <= phase3End) {
                    float t3 = (enterT - phase1Duration - phase2Duration) / phase3Duration;
                    if (t3 > 1.0f) t3 = 1.0f;
                    guyPos = glm::mix(guyJustInside, guyFurtherInside, t3);
                    guyYaw = yawAfterTurn;
                }
                else {
                    guyPos = guyFurtherInside;
                    float phase4Duration = 1.0f - phase3End;
                    float t4 = (phase4Duration > 0.0001f) ? (enterT - phase3End) / phase4Duration : 1.0f;
                    if (t4 > 1.0f) t4 = 1.0f;
                    guyYaw = yawAfterTurn + t4 * turn180;
                }

                float guyScale = isPoliceman ? policemanScale : 0.18f;
                if (!isPoliceman && slot.modelIndex < (int)guyModelScales.size())
                    guyScale = guyModelScales[slot.modelIndex];
                glm::mat4 guyModel = glm::translate(glm::mat4(1.0f), guyPos);
                guyModel = glm::rotate(guyModel, guyYaw, glm::vec3(0.0f, 1.0f, 0.0f));
                guyModel = glm::scale(guyModel, glm::vec3(guyScale));
                drawBusModel(busModelShader, guyMeshes, proj, view, guyModel, lightDir, lightColor, camPos, interiorLightPos, interiorLightColor, interiorLightIntensity);
            }
        }

        int mapSize = mapViewportSize();
        int mapHeight = (int)(mapSize * 0.8f); // a bit less high
        glViewport(screenWidth - mapSize, screenHeight - mapHeight, mapSize, mapHeight);
        glDisable(GL_DEPTH_TEST);  // mapa/2D bez dubine
        drawCurve(lineShader, VAOcurve, curvePoints);
        std::vector<float> stations = drawStations(stationShader, textShader, VAOstation, N, points, stationsWithColor);
        drawBus(busShader, VAObus, bus, curve, curvePoints, position, stations, deltaTime);
        if (controlOn) {
            drawControl(controlShader);  
        }
        // 2D door in scaled right-angle 2D map viewport (bottom-left corner)
        const float doorMapX = 12.0f;
        const float doorMapY = 12.0f;
        const float doorMapW = (float)mapSize * 0.18f;
        const float doorMapH = doorMapW * (900.0f / 700.0f);  // keep aspect
        drawDoor(doorShader, VAOdoor, isOpen, mapSize, mapHeight, doorMapX, doorMapY, doorMapW, doorMapH);

        std::string info = "Broj putnika: " + std::to_string(travelers) +
            "  Broj naplacenih kazni: " + std::to_string(punishments);

        drawText(textShader, info,
            screenWidth - 730.0f,     
            60.0f,                   
            0.8f,                    
            0.6f, 0.3f, 0.2f);      

        drawText(textShader,
            "Veljko Joksovic SV56/2022",
            screenWidth - 450.0f,                    
            screenHeight - 50.0f,     
            0.7f,
            0.8f, 0.6f, 0.4f);
        if (depthTestEnabled) glEnable(GL_DEPTH_TEST);  // vrati stanje prema podešavanju

        glfwSwapBuffers(window);
        glfwPollEvents();

        // 75 FPS frame limiter
        const double targetFrameTime = 1.0 / 75.0;
        double frameEnd = glfwGetTime();
        double elapsed = frameEnd - currentTime;
        if (elapsed < targetFrameTime) {
            std::this_thread::sleep_for(std::chrono::duration<double>(targetFrameTime - elapsed));
        }
    }

    std::cout << "Zatvaranje programa..." << std::endl;
    glDeleteProgram(stationShader);
    glDeleteProgram(busShader);
    glDeleteProgram(textShader);
	glDeleteProgram(lineShader);
	glDeleteProgram(doorShader);
	glDeleteProgram(controlShader);
    glDeleteProgram(busModelShader);
    glDeleteProgram(roadShader);
    if (roadTexture != 0) glDeleteTextures(1, &roadTexture);
    if (VAOroad != 0) glDeleteVertexArrays(1, &VAOroad);
    if (VBOroad != 0) glDeleteBuffers(1, &VBOroad);
    if (EBOroad != 0) glDeleteBuffers(1, &EBOroad);
    glDeleteVertexArrays(1, &VAOcurve);
    glDeleteVertexArrays(1, &VAOstation);
    glDeleteVertexArrays(1, &VAObus);
    glDeleteVertexArrays(1, &textVAO);
    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}