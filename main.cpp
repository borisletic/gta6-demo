#define _CRT_SECURE_NO_WARNINGS

#include <iostream>
#include <vector>
#include <cmath>
#include <sstream>
#include <string>
#include <thread>
#include <chrono> 
#include <GL/glew.h>
#include <GLFW/glfw3.h>


#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

unsigned int loadTexture(const char* path) {
    unsigned int textureID;
    glGenTextures(1, &textureID);

    int width, height, nrComponents;
    unsigned char* data = stbi_load(path, &width, &height, &nrComponents, 0);
    if (data) {
        GLenum format;
        if (nrComponents == 1)
            format = GL_RED;
        else if (nrComponents == 3)
            format = GL_RGB;
        else if (nrComponents == 4)
            format = GL_RGBA;

        glBindTexture(GL_TEXTURE_2D, textureID);
        glTexImage2D(GL_TEXTURE_2D, 0, format, width, height, 0, format, GL_UNSIGNED_BYTE, data);
        glGenerateMipmap(GL_TEXTURE_2D);

        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

        stbi_image_free(data);
        std::cout << "Loaded texture: " << path << " (ID: " << textureID << ", Width: " << width << ", Height: " << height << ", Format: " << format << ")" << std::endl;
    }
    else {
        std::cerr << "Texture failed to load at path: " << path << std::endl;
        stbi_image_free(data);
    }

    return textureID;
}


static unsigned int compileShader(GLenum type, const char* src) {
    unsigned int sh = glCreateShader(type);
    glShaderSource(sh, 1, &src, nullptr);
    glCompileShader(sh);
    int success;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &success);
    if (!success) {
        char info[512];
        glGetShaderInfoLog(sh, 512, nullptr, info);
        std::cerr << "Shader compile error: " << info << std::endl;
    }
    return sh;
}

static unsigned int createProgram(const char* vs, const char* fs) {
    unsigned int vsid = compileShader(GL_VERTEX_SHADER, vs);
    unsigned int fsid = compileShader(GL_FRAGMENT_SHADER, fs);
    unsigned int prog = glCreateProgram();
    glAttachShader(prog, vsid);
    glAttachShader(prog, fsid);
    glLinkProgram(prog);
    int success;
    glGetProgramiv(prog, GL_LINK_STATUS, &success);
    if (!success) {
        char info[512];
        glGetProgramInfoLog(prog, 512, nullptr, info);
        std::cerr << "Program link error: " << info << std::endl;
    }
    glDeleteShader(vsid);
    glDeleteShader(fsid);
    return prog;
}



static int   gWindowWidth = 1280;
static int   gWindowHeight = 720;
static float gDeltaTime = 0.f;
static float gLastFrame = 0.f;


struct Camera {
    glm::vec3 Position;
    glm::vec3 Front;
    glm::vec3 Up;
    float Yaw;    // in degrees
    float Pitch;  // in degrees

    Camera(const glm::vec3& startPos, float yaw, float pitch)
        : Position(startPos), Yaw(yaw), Pitch(pitch)
    {
        updateVectors();
    }
    void updateVectors() {

        glm::vec3 front;
        front.x = cos(glm::radians(Yaw)) * cos(glm::radians(Pitch));
        front.y = sin(glm::radians(Pitch));
        front.z = sin(glm::radians(Yaw)) * cos(glm::radians(Pitch));
        Front = glm::normalize(front);
        Up = glm::vec3(0.f, 1.f, 0.f);
    }
    glm::mat4 getViewMatrix() {
        return glm::lookAt(Position, Position + Front, Up);
    }
};

static Camera gCamera(glm::vec3(0.f, 1.2f, 0.f), -90.f, 0.f);


// Car state variables
// When gCarAngle == 0, the car moves in the –Z direction.
static float     gCarSpeed = 0.f;       // current speed
static float     gAcceleration = 3.f;       // acceleration
static float     gFriction = 1.f;       // friction
static float     gBrakePower = 5.f;       // braking power
static float     gWheelAngle = 0.f;       // simulated steering wheel angle (visualization)
static glm::vec3 gCarPosition = glm::vec3(0.f); // car's position in world space
static float     gCarAngle = 0.f;       // in degrees; 0 means moving along (0,0,-1)


// Retro FBO (for the 2D rear-view mirror)
static unsigned int gFBO = 0;
static unsigned int gFBOColorTex = 0;
static unsigned int gFBORBO = 0;
static int          gMirrorWidth = 512;
static int          gMirrorHeight = 512;


// Headlights, instrument lights, and toggle flags
static bool  gHeadlightsOn = false;
static bool  gHighBeams = false;
static bool  gShowSteeringWheel = true;
// Lamp positions on the instrument panel (relative to the car)
static std::vector<glm::vec3> gLampPositions = {
    glm::vec3(-0.5f, 1.15f, 2.1f),
    glm::vec3(0.0f, 1.15f, 2.1f),
    glm::vec3(0.5f, 1.15f, 2.1f)
};
// Toggle debounce flags
static bool gToggleVPressed = false;
static bool gToggleBPressed = false;

// Headlight properties
static float gShortBeamIntensity = 1.0f;
static float gLongBeamIntensity = 2.0f;
static float gShortBeamCutOff = glm::cos(glm::radians(18.0f));
static float gLongBeamCutOff = glm::cos(glm::radians(12.0f));
static float gShortBeamOuterCutOff = glm::cos(glm::radians(25.0f));
static float gLongBeamOuterCutOff = glm::cos(glm::radians(15.0f));

const char* dashboardVertexSrc = R"(
#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aTexCoord;

out vec2 TexCoord;

uniform mat4 model;
uniform mat4 view;
uniform mat4 projection;

void main()
{
    TexCoord = aTexCoord;
    gl_Position = projection * view * model * vec4(aPos, 1.0);
}
)";

const char* dashboardFragmentSrc = R"(
#version 330 core
out vec4 FragColor;

in vec2 TexCoord;

uniform sampler2D texture1;

void main()
{
    FragColor = texture(texture1, TexCoord);
}
)";


const char* vertexSrc = R"(
#version 330 core
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aNormal;
layout(location=2) in vec2 aTex;

uniform mat4 model;
uniform mat4 view;
uniform mat4 projection;

out vec3 FragPos;
out vec3 Normal;
out vec2 TexCoord;

void main() {
    FragPos = vec3(model * vec4(aPos, 1.0));
    Normal = mat3(transpose(inverse(model))) * aNormal;
    TexCoord = aTex;
    gl_Position = projection * view * vec4(FragPos, 1.0);
}
)";


const char* fragmentSrc = R"(
#version 330 core

struct DirLight {
    vec3 direction;
    vec3 ambient;
    vec3 diffuse;
    vec3 specular;
};

struct SpotLight {
    vec3 position;
    vec3 direction;
    float cutOff;
    float outerCutOff;
    vec3 ambient;
    vec3 diffuse;
    vec3 specular;
    float constant;
    float linear;
    float quadratic;
};

struct PointLight {
    vec3 position;
    vec3 ambient;
    vec3 diffuse;
    vec3 specular;
    float constant;
    float linear;
    float quadratic;
};

#define MAX_POINT_LIGHTS 6

in vec3 FragPos;
in vec3 Normal;
in vec2 TexCoord;
out vec4 FragColor;

uniform DirLight   dirLight;
uniform SpotLight  spotLight;
uniform PointLight pointLights[MAX_POINT_LIGHTS];
uniform int        numPointLights;
uniform vec3 viewPos;
uniform float shininess;
uniform vec4 objectColor; // (r,g,b,a)
uniform bool useAlpha;    // for tinted glass: enable alpha and tint
uniform bool useTexture;  // for ground: use procedural texture

uniform sampler2D diffuseMap;
uniform sampler2D specularMap;

uniform float headlightIntensity;
uniform float headlightCutOff;
uniform float headlightOuterCutOff;

vec3 CalcDirLight(DirLight light, vec3 normal, vec3 viewDir) {
    vec3 ld = normalize(-light.direction);
    float diff = max(dot(normal, ld), 0.0);
    vec3 reflectDir = reflect(-ld, normal);
    float spec = pow(max(dot(viewDir, reflectDir), 0.0), shininess);
    return light.ambient + light.diffuse * diff + light.specular * spec;
}

vec3 CalcPointLight(PointLight pl, vec3 normal, vec3 fragPos, vec3 viewDir) {
    vec3 lDir = normalize(pl.position - fragPos);
    float diff = max(dot(normal, lDir), 0.0);
    vec3 reflectDir = reflect(-lDir, normal);
    float spec = pow(max(dot(viewDir, reflectDir), 0.0), shininess);
    float dist = length(pl.position - fragPos);
    float att = 1.0 / (pl.constant + pl.linear * dist + pl.quadratic * dist * dist);
    return (pl.ambient + pl.diffuse * diff + pl.specular * spec) * att;
}

vec3 CalcSpotLight(SpotLight sp, vec3 normal, vec3 fragPos, vec3 viewDir) {
    vec3 lDir = normalize(sp.position - fragPos);
    float theta = dot(lDir, normalize(-sp.direction));
    if(theta > sp.outerCutOff) {
        float epsilon = sp.cutOff - sp.outerCutOff;
        float intensity = clamp((theta - sp.outerCutOff) / epsilon, 0.0, 1.0);
        float diff = max(dot(normal, lDir), 0.0);
        vec3 reflectDir = reflect(-lDir, normal);
        float spec = pow(max(dot(viewDir, reflectDir), 0.0), shininess);
        float dist = length(sp.position - fragPos);
        float att = 1.0 / (sp.constant + sp.linear * dist + sp.quadratic * dist * dist);
        return (sp.ambient * intensity + sp.diffuse * diff * intensity + sp.specular * spec * intensity) * att;
    }
    return vec3(0.0);
}

void main() {
    vec3 norm = normalize(Normal);
    vec3 viewDir = normalize(viewPos - FragPos);
    vec3 result = CalcDirLight(dirLight, norm, viewDir);
    for (int i = 0; i < numPointLights; i++)
        result += CalcPointLight(pointLights[i], norm, FragPos, viewDir);
    result += CalcSpotLight(spotLight, norm, FragPos, viewDir);
    
    // Apply diffuse and specular maps for the ground texture
    if(useTexture) {
        vec3 diffuseColor = texture(diffuseMap, TexCoord).rgb;
        vec3 specularColor = texture(specularMap, TexCoord).rgb;
        result = result * diffuseColor + specularColor;
    } else {
        result *= objectColor.rgb;
    }
    
    // For tinted glass: apply a blue tint and darken the upper edge
    if(useAlpha) {
        float tintFactor = 0.2;
        result = mix(result, result * vec3(0.7, 0.8, 1.0), tintFactor);
        float darkFactor = smoothstep(1.8, 2.0, FragPos.y);
        result *= mix(1.0, 0.5, darkFactor);
    }
    
    float alpha = (useAlpha ? objectColor.a : 1.0);
    FragColor = vec4(result, alpha);
}
)";





const char* retroQuadVert = R"(
#version 330 core
layout(location=0) in vec3 aPos;
layout(location=1) in vec2 aTex;
out vec2 TexCoord;
uniform mat4 ortho;
void main() {
    TexCoord = aTex;
    gl_Position = ortho * vec4(aPos, 1.0);
}
)";

const char* retroQuadFrag = R"(
#version 330 core
in vec2 TexCoord;
out vec4 FragColor;
uniform sampler2D screenTex;
void main() {
    FragColor = texture(screenTex, TexCoord);
}
)";


unsigned int gRetroVAO = 0, gRetroVBO = 0, gRetroEBO = 0;
void initRetroFBO() {
    glGenFramebuffers(1, &gFBO);
    glBindFramebuffer(GL_FRAMEBUFFER, gFBO);
    glGenTextures(1, &gFBOColorTex);
    glBindTexture(GL_TEXTURE_2D, gFBOColorTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, gMirrorWidth, gMirrorHeight,
        0, GL_RGB, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
        GL_TEXTURE_2D, gFBOColorTex, 0);
    glGenRenderbuffers(1, &gFBORBO);
    glBindRenderbuffer(GL_RENDERBUFFER, gFBORBO);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8,
        gMirrorWidth, gMirrorHeight);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
        GL_RENDERBUFFER, gFBORBO);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        std::cerr << "Retro FBO not complete!" << std::endl;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    // Setup quad for the retrovisor (placed in the screen corner)
    float quadVerts[] = {
        // pos(x,y)      texcoord (s,t)
        -0.9f,  0.9f,    0.f, 1.f,
        -0.6f,  0.9f,    1.f, 1.f,
        -0.6f,  0.6f,    1.f, 0.f,
        -0.9f,  0.6f,    0.f, 0.f
    };
    unsigned int inds[] = { 0, 1, 2, 2, 3, 0 };
    glGenVertexArrays(1, &gRetroVAO);
    glGenBuffers(1, &gRetroVBO);
    glGenBuffers(1, &gRetroEBO);
    glBindVertexArray(gRetroVAO);
    glBindBuffer(GL_ARRAY_BUFFER, gRetroVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quadVerts), quadVerts, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gRetroEBO);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(inds), inds, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));
    glEnableVertexAttribArray(1);
    glBindVertexArray(0);
}


struct Mesh {
    unsigned int VAO, VBO, EBO;
    size_t indexCount;
};

Mesh makePlane(float size = 50.f) {
    float half = size;
    float verts[] = {
        // pos             normal   uv
        -half, 0.f,  half,  0,1,0,   0, size / 2,
         half, 0.f,  half,  0,1,0,   size / 2, size / 2,
         half, 0.f, -half,  0,1,0,   size / 2, 0,
        -half, 0.f, -half,  0,1,0,   0, 0
    };
    unsigned int inds[] = { 0, 1, 2, 2, 3, 0 };
    Mesh m;
    glGenVertexArrays(1, &m.VAO);
    glGenBuffers(1, &m.VBO);
    glGenBuffers(1, &m.EBO);
    glBindVertexArray(m.VAO);
    glBindBuffer(GL_ARRAY_BUFFER, m.VBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.EBO);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(inds), inds, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(6 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glBindVertexArray(0);
    m.indexCount = 6;
    return m;
}

static void drawMesh(unsigned int prog,
    unsigned int VAO, size_t indicesCount,
    const glm::mat4& model,
    const glm::mat4& view,
    const glm::mat4& proj,
    const glm::vec4& color,
    bool useAlpha,
    bool useTexture)
{
    glUseProgram(prog);
    glUniformMatrix4fv(glGetUniformLocation(prog, "model"), 1, GL_FALSE, glm::value_ptr(model));
    glUniformMatrix4fv(glGetUniformLocation(prog, "view"), 1, GL_FALSE, glm::value_ptr(view));
    glUniformMatrix4fv(glGetUniformLocation(prog, "projection"), 1, GL_FALSE, glm::value_ptr(proj));
    glUniform4fv(glGetUniformLocation(prog, "objectColor"), 1, glm::value_ptr(color));
    glUniform1i(glGetUniformLocation(prog, "useAlpha"), (useAlpha ? 1 : 0));
    glUniform1i(glGetUniformLocation(prog, "useTexture"), (useTexture ? 1 : 0));
    glUniform1f(glGetUniformLocation(prog, "shininess"), 32.f);
    glUniform3fv(glGetUniformLocation(prog, "viewPos"), 1, glm::value_ptr(gCamera.Position));

    // Directional light
    glUniform3fv(glGetUniformLocation(prog, "dirLight.direction"), 1, glm::value_ptr(glm::vec3(-1.f, -1.f, -100.f)));
    glUniform3fv(glGetUniformLocation(prog, "dirLight.ambient"), 1, glm::value_ptr(glm::vec3(0.3f)));
    glUniform3fv(glGetUniformLocation(prog, "dirLight.diffuse"), 1, glm::value_ptr(glm::vec3(0.7f, 0.6f, 0.5f)));
    glUniform3fv(glGetUniformLocation(prog, "dirLight.specular"), 1, glm::value_ptr(glm::vec3(1.f, 0.9f, 0.8f)));

    // Spotlight properties (EXCLUDES position/direction - set in main loop)
    float co = gHighBeams ? gLongBeamCutOff : gShortBeamCutOff;
    float oco = gHighBeams ? gLongBeamOuterCutOff : gShortBeamOuterCutOff;
    float intensity = gHighBeams ? gLongBeamIntensity : gShortBeamIntensity;

    glm::vec3 spAmbient(0.f), spDiffuse(0.f), spSpecular(0.f);
    if (gHeadlightsOn) {
        spAmbient = glm::vec3(0.05f) * intensity;
        spDiffuse = glm::vec3(0.8f) * intensity;
        spSpecular = glm::vec3(1.f) * intensity;
    }

    glUniform1f(glGetUniformLocation(prog, "spotLight.cutOff"), co);
    glUniform1f(glGetUniformLocation(prog, "spotLight.outerCutOff"), oco);
    glUniform3fv(glGetUniformLocation(prog, "spotLight.ambient"), 1, glm::value_ptr(spAmbient));
    glUniform3fv(glGetUniformLocation(prog, "spotLight.diffuse"), 1, glm::value_ptr(spDiffuse));
    glUniform3fv(glGetUniformLocation(prog, "spotLight.specular"), 1, glm::value_ptr(spSpecular));
    glUniform1f(glGetUniformLocation(prog, "spotLight.constant"), 1.f);
    glUniform1f(glGetUniformLocation(prog, "spotLight.linear"), 0.09f);
    glUniform1f(glGetUniformLocation(prog, "spotLight.quadratic"), 0.032f);

    // Headlight intensity uniforms
    glUniform1f(glGetUniformLocation(prog, "headlightIntensity"), intensity);
    glUniform1f(glGetUniformLocation(prog, "headlightCutOff"), co);
    glUniform1f(glGetUniformLocation(prog, "headlightOuterCutOff"), oco);

    glBindVertexArray(VAO);
    glDrawElements(GL_TRIANGLES, (GLsizei)indicesCount, GL_UNSIGNED_INT, 0);
    glBindVertexArray(0);
}




Mesh createSphere(float radius, int sectorCount, int stackCount) {
    std::vector<float> vertices;
    std::vector<unsigned int> indices;

    float x, y, z, xy;                              // vertex position
    float nx, ny, nz, lengthInv = 1.0f / radius;    // normal
    float s, t;                                     // texCoord

    float sectorStep = 2 * M_PI / sectorCount;
    float stackStep = M_PI / stackCount;
    float sectorAngle, stackAngle;

    for (int i = 0; i <= stackCount; ++i) {
        stackAngle = M_PI / 2 - i * stackStep;        // starting from pi/2 to -pi/2
        xy = radius * cosf(stackAngle);             // r * cos(u)
        z = radius * sinf(stackAngle);              // r * sin(u)

        for (int j = 0; j <= sectorCount; ++j) {
            sectorAngle = j * sectorStep;           // starting from 0 to 2pi

            // vertex position (x, y, z)
            x = xy * cosf(sectorAngle);             // r * cos(u) * cos(v)
            y = xy * sinf(sectorAngle);             // r * cos(u) * sin(v)
            vertices.push_back(x);
            vertices.push_back(y);
            vertices.push_back(z);

            // normalized vertex normal (nx, ny, nz)
            nx = x * lengthInv;
            ny = y * lengthInv;
            nz = z * lengthInv;
            vertices.push_back(nx);
            vertices.push_back(ny);
            vertices.push_back(nz);

            // vertex tex coord (s, t) range between [0, 1]
            s = (float)j / sectorCount;
            t = (float)i / stackCount;
            vertices.push_back(s);
            vertices.push_back(t);
        }
    }

    // indices
    int k1, k2;
    for (int i = 0; i < stackCount; ++i) {
        k1 = i * (sectorCount + 1);     // beginning of current stack
        k2 = k1 + sectorCount + 1;      // beginning of next stack

        for (int j = 0; j < sectorCount; ++j, ++k1, ++k2) {
            // 2 triangles per sector excluding first and last stacks
            if (i != 0) {
                indices.push_back(k1);
                indices.push_back(k2);
                indices.push_back(k1 + 1);
            }

            if (i != (stackCount - 1)) {
                indices.push_back(k1 + 1);
                indices.push_back(k2);
                indices.push_back(k2 + 1);
            }
        }
    }

    Mesh sphere;
    glGenVertexArrays(1, &sphere.VAO);
    glGenBuffers(1, &sphere.VBO);
    glGenBuffers(1, &sphere.EBO);

    glBindVertexArray(sphere.VAO);

    glBindBuffer(GL_ARRAY_BUFFER, sphere.VBO);
    glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(float), &vertices[0], GL_STATIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, sphere.EBO);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(unsigned int), &indices[0], GL_STATIC_DRAW);

    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(6 * sizeof(float)));
    glEnableVertexAttribArray(2);

    glBindVertexArray(0);

    sphere.indexCount = indices.size();
    return sphere;
}

Mesh createQuad(float width, float height) {
    float halfWidth = width / 2.0f;
    float halfHeight = height / 2.0f;
    float vertices[] = {
        // positions          // texture coords
        -halfWidth, -halfHeight, 0.0f,  0.0f, 1.0f,
         halfWidth, -halfHeight, 0.0f,  1.0f, 1.0f,
         halfWidth,  halfHeight, 0.0f,  1.0f, 0.0f,
        -halfWidth,  halfHeight, 0.0f,  0.0f, 0.0f
    };
    unsigned int indices[] = {
        0, 1, 2,
        2, 3, 0
    };

    Mesh quad;
    glGenVertexArrays(1, &quad.VAO);
    glGenBuffers(1, &quad.VBO);
    glGenBuffers(1, &quad.EBO);

    glBindVertexArray(quad.VAO);

    glBindBuffer(GL_ARRAY_BUFFER, quad.VBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, quad.EBO);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indices), indices, GL_STATIC_DRAW);

    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(1);

    glBindVertexArray(0);

    quad.indexCount = 6;
    return quad;
}



Mesh createCylinder(float radius, float height, int sectorCount) {
    std::vector<float> vertices;
    std::vector<unsigned int> indices;

    float x, y, z;                              // vertex position
    float nx, ny, nz, lengthInv = 1.0f / radius;    // normal
    float s, t;                                     // texCoord

    float sectorStep = 2 * M_PI / sectorCount;
    float sectorAngle;

    for (int i = 0; i <= 1; ++i) {
        z = (i == 0) ? 0.0f : height;

        for (int j = 0; j <= sectorCount; ++j) {
            sectorAngle = j * sectorStep;

            // vertex position (x, y, z)
            x = radius * cosf(sectorAngle);
            y = radius * sinf(sectorAngle);
            vertices.push_back(x);
            vertices.push_back(y);
            vertices.push_back(z);

            // normalized vertex normal (nx, ny, nz)
            nx = x * lengthInv;
            ny = y * lengthInv;
            nz = 0.0f;
            vertices.push_back(nx);
            vertices.push_back(ny);
            vertices.push_back(nz);

            // vertex tex coord (s, t) range between [0, 1]
            s = (float)j / sectorCount;
            t = (float)i;
            vertices.push_back(s);
            vertices.push_back(t);
        }
    }

    // indices
    int k1, k2;
    for (int i = 0; i < 1; ++i) {
        k1 = i * (sectorCount + 1);     // beginning of current stack
        k2 = k1 + sectorCount + 1;      // beginning of next stack

        for (int j = 0; j < sectorCount; ++j, ++k1, ++k2) {
            indices.push_back(k1);
            indices.push_back(k2);
            indices.push_back(k1 + 1);

            indices.push_back(k1 + 1);
            indices.push_back(k2);
            indices.push_back(k2 + 1);
        }
    }

    Mesh cylinder;
    glGenVertexArrays(1, &cylinder.VAO);
    glGenBuffers(1, &cylinder.VBO);
    glGenBuffers(1, &cylinder.EBO);

    glBindVertexArray(cylinder.VAO);

    glBindBuffer(GL_ARRAY_BUFFER, cylinder.VBO);
    glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(float), &vertices[0], GL_STATIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, cylinder.EBO);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(unsigned int), &indices[0], GL_STATIC_DRAW);

    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(6 * sizeof(float)));
    glEnableVertexAttribArray(2);

    glBindVertexArray(0);

    cylinder.indexCount = indices.size();
    return cylinder;
}


Mesh gBobbleheadHead, gBobbleheadBody;
void initBobblehead() {
    gBobbleheadHead = createSphere(0.2f, 36, 18);
    gBobbleheadBody = createCylinder(0.1f, 0.4f, 36);
}

void drawBobblehead(unsigned int prog, const glm::mat4& cabinModel, const glm::mat4& view, const glm::mat4& proj, float currentTime) {
    float angle = sin(currentTime * 3.f) * 20.f;
    glm::vec3 bobbleheadOffset(0.9f, 0.8f, 0.2f);


    glm::mat4 bodyModel = cabinModel * glm::translate(glm::mat4(1.f), bobbleheadOffset);
    bodyModel = glm::rotate(bodyModel, glm::radians(90.f), glm::vec3(1, 0, 0));
    bodyModel = glm::scale(bodyModel, glm::vec3(1.f));
    drawMesh(prog, gBobbleheadBody.VAO, gBobbleheadBody.indexCount, bodyModel, view, proj, glm::vec4(0.5f, 0.5f, 0.5f, 1.f), false, false);


    glm::mat4 headModel = bodyModel * glm::translate(glm::mat4(1.f), glm::vec3(-0.065f, 0.1f, -0.1f));
    headModel = glm::rotate(headModel, glm::radians(angle), glm::vec3(0, 0, 1));
    headModel = glm::scale(headModel, glm::vec3(1.f));
    drawMesh(prog, gBobbleheadHead.VAO, gBobbleheadHead.indexCount, headModel, view, proj, glm::vec4(0.9f, 0.6f, 0.2f, 1.f), false, false);
}




static unsigned int gCabinVAO = 0, gCabinIndexCount = 0;
void initCabin() {
    float cabinVerts[] = {
        // Floor (y=0): x in [-2,2], z in [0,3]
        -2.f, 0.f, 3.f,    0,1,0,    0,0,
         2.f, 0.f, 3.f,    0,1,0,    1,0,
         2.f, 0.f, 0.f,    0,1,0,    1,1,
        -2.f, 0.f, 0.f,    0,1,0,    0,1,
        // Roof (y=2)
        -2.f, 2.f, 3.f,    0,-1,0,   0,0,
         2.f, 2.f, 3.f,    0,-1,0,   1,0,
         2.f, 2.f, 0.f,    0,-1,0,   1,1,
        -2.f, 2.f, 0.f,    0,-1,0,   0,1,
        // Rear wall (z=3, y from 0 to 2)
        -2.f, 0.f, 3.f,    0,0,1,    0,0,
         2.f, 0.f, 3.f,    0,0,1,    1,0,
         2.f, 2.f, 3.f,    0,0,1,    1,1,
        -2.f, 2.f, 3.f,    0,0,1,    0,1,
        // Left wall (x=-2)
        -2.f, 0.f, 0.f,   -1,0,0,    0,0,
        -2.f, 0.f, 3.f,   -1,0,0,    1,0,
        -2.f, 2.f, 3.f,   -1,0,0,    1,1,
        -2.f, 2.f, 0.f,   -1,0,0,    0,1,
        // Right wall (x=2)
         2.f, 0.f, 3.f,    1,0,0,    0,0,
         2.f, 0.f, 0.f,    1,0,0,    1,0,
         2.f, 2.f, 0.f,    1,0,0,    1,1,
         2.f, 2.f, 3.f,    1,0,0,    0,1
    };
    unsigned int cabinInds[] = {
        0,1,2, 2,3,0,         // Floor
        4,5,6, 6,7,4,         // Roof
        8,9,10, 10,11,8,      // Rear wall
        12,13,14, 14,15,12,    // Left wall
        16,17,18, 18,19,16     // Right wall
    };
    gCabinIndexCount = sizeof(cabinInds) / sizeof(cabinInds[0]);
    unsigned int VBO, EBO;
    glGenVertexArrays(1, &gCabinVAO);
    glGenBuffers(1, &VBO);
    glGenBuffers(1, &EBO);
    glBindVertexArray(gCabinVAO);
    glBindBuffer(GL_ARRAY_BUFFER, VBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(cabinVerts), cabinVerts, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, EBO);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(cabinInds), cabinInds, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(6 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glBindVertexArray(0);
}


static unsigned int gGlassVAO = 0, gGlassIndexCount = 0;
void initGlass() {
    float glassVerts[] = {
        -3.f, -1.f, 0.f,   0,0,-1,   0,0,
         3.f, -1.f, 0.f,   0,0,-1,   1,0,
         3.f, 3.f, 0.f,   0,0,-1,   1,1,
        -3.f, 3.f, 0.f,   0,0,-1,   0,1
    };
    unsigned int inds[] = { 0,1,2, 2,3,0 };
    gGlassIndexCount = 6;
    unsigned int VBO, EBO;
    glGenVertexArrays(1, &gGlassVAO);
    glGenBuffers(1, &VBO);
    glGenBuffers(1, &EBO);
    glBindVertexArray(gGlassVAO);
    glBindBuffer(GL_ARRAY_BUFFER, VBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(glassVerts), glassVerts, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, EBO);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(inds), inds, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(6 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glBindVertexArray(0);
}


static unsigned int dPanelVAO = 0, dPanelIndexCount = 0;
void initFrontPanel() {
    float panelVerts[] = {
        -3.f, -3.f, 0.f,   0,0,-1,   0,0,  // Bottom-left
         3.f, -3.f, 0.f,   0,0,-1,   1,0,  // Bottom-right
         3.f,  0.25f, 0.35f,   0,0,-1,   1,1,  // Top-right
        -3.f,  0.25f, 0.35f,   0,0,-1,   0,1   // Top-left
    };
    unsigned int panelInds[] = { 0,1,2, 2,3,0 };
    dPanelIndexCount = 6;
    unsigned int VBO, EBO;
    glGenVertexArrays(1, &dPanelVAO);
    glGenBuffers(1, &VBO);
    glGenBuffers(1, &EBO);
    glBindVertexArray(dPanelVAO);
    glBindBuffer(GL_ARRAY_BUFFER, VBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(panelVerts), panelVerts, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, EBO);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(panelInds), panelInds, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(6 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glBindVertexArray(0);
}




static unsigned int gPanelVAO = 0;
static size_t gPanelIndexCount = 0;
void initInstrumentPanel() {

    float panelVerts[] = {
        -1.f, 1.f, 2.5f,   0,0,1,   0,0,
         1.f, 1.f, 2.5f,   0,0,1,   1,0,
         1.f, 1.f, 3.f,    0,0,1,   1,1,
        -1.f, 1.f, 3.f,    0,0,1,   0,1
    };
    unsigned int inds[] = { 0,1,2, 2,3,0 };
    gPanelIndexCount = 6;
    unsigned int VBO, EBO;
    glGenVertexArrays(1, &gPanelVAO);
    glGenBuffers(1, &VBO);
    glGenBuffers(1, &EBO);
    glBindVertexArray(gPanelVAO);
    glBindBuffer(GL_ARRAY_BUFFER, VBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(panelVerts), panelVerts, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, EBO);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(inds), inds, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(6 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glBindVertexArray(0);
}

static unsigned int gSteeringWheelVAO = 0;
static size_t gSteeringWheelIndexCount = 0;
void initSteeringWheel() {
    const int segments = 40;
    std::vector<float> vertices;
    std::vector<unsigned int> indices;
    float radius = 0.8f;
    float thickness = 0.1f;
    for (int i = 0; i <= segments; i++) {
        float angle = 2 * M_PI * i / segments;
        float x = cos(angle);
        float y = sin(angle);
        // inner ring vertex
        vertices.push_back((radius - thickness) * x);
        vertices.push_back((radius - thickness) * y);
        vertices.push_back(0.f);
        vertices.insert(vertices.end(), { 0.f, 0.f, 1.f });
        vertices.push_back((float)i / segments);
        vertices.push_back(0.f);
        // outer ring vertex
        vertices.push_back((radius + thickness) * x);
        vertices.push_back((radius + thickness) * y);
        vertices.push_back(0.f);
        vertices.insert(vertices.end(), { 0.f, 0.f, 1.f });
        vertices.push_back((float)i / segments);
        vertices.push_back(1.f);
    }
    for (int i = 0; i < segments; i++) {
        int idx = i * 2;
        indices.push_back(idx);
        indices.push_back(idx + 1);
        indices.push_back(idx + 2);
        indices.push_back(idx + 1);
        indices.push_back(idx + 3);
        indices.push_back(idx + 2);
    }
    gSteeringWheelIndexCount = indices.size();
    unsigned int VBO, EBO;
    glGenVertexArrays(1, &gSteeringWheelVAO);
    glGenBuffers(1, &VBO);
    glGenBuffers(1, &EBO);
    glBindVertexArray(gSteeringWheelVAO);
    glBindBuffer(GL_ARRAY_BUFFER, VBO);
    glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(float), vertices.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, EBO);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(unsigned int), indices.data(), GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(6 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glBindVertexArray(0);
}


static bool gToggleTPressed = false;

void processCarControls(GLFWwindow* w) {

    static bool isForwardGear = true;


    if (glfwGetKey(w, GLFW_KEY_T) == GLFW_PRESS && !gToggleTPressed) {
        isForwardGear = !isForwardGear;
        gToggleTPressed = true;
    }
    else if (glfwGetKey(w, GLFW_KEY_T) == GLFW_RELEASE) {
        gToggleTPressed = false;
    }


    bool wPressed = (glfwGetKey(w, GLFW_KEY_W) == GLFW_PRESS);
    if (wPressed) {
        float sign = isForwardGear ? 1.f : -1.f;
        gCarSpeed += sign * gAcceleration * gDeltaTime;
    }


    if (glfwGetKey(w, GLFW_KEY_S) == GLFW_PRESS) {
        if (gCarSpeed > 0.f) gCarSpeed -= gBrakePower * gDeltaTime;
        if (gCarSpeed < 0.f) gCarSpeed += gBrakePower * gDeltaTime;
    }


    if (!wPressed) {
        if (gCarSpeed > 0.f) {
            gCarSpeed -= gFriction * gDeltaTime;
            if (gCarSpeed < 0.f) gCarSpeed = 0.f;
        }
        else if (gCarSpeed < 0.f) {
            gCarSpeed += gFriction * gDeltaTime;
            if (gCarSpeed > 0.f) gCarSpeed = 0.f;
        }
    }


    if (gCarSpeed > 15.f)  gCarSpeed = 15.f;
    if (gCarSpeed < -10.f) gCarSpeed = -10.f;

    if (gCarSpeed != 0.f) {
        float turnSpeed = 45.f; // degrees per second
        if (glfwGetKey(w, GLFW_KEY_A) == GLFW_PRESS)
            gCarAngle += turnSpeed * gDeltaTime;
        if (glfwGetKey(w, GLFW_KEY_D) == GLFW_PRESS)
            gCarAngle -= turnSpeed * gDeltaTime;
    }


    if (glfwGetKey(w, GLFW_KEY_H) == GLFW_PRESS)
        gHeadlightsOn = true;
    if (glfwGetKey(w, GLFW_KEY_J) == GLFW_PRESS)
        gHeadlightsOn = false;
    if (glfwGetKey(w, GLFW_KEY_B) == GLFW_PRESS) {
        if (!gToggleBPressed) {
            gHighBeams = !gHighBeams;
            gToggleBPressed = true;
        }
    }
    else {
        gToggleBPressed = false;
    }
    if (glfwGetKey(w, GLFW_KEY_V) == GLFW_PRESS) {
        if (!gToggleVPressed) {
            gShowSteeringWheel = !gShowSteeringWheel;
            gToggleVPressed = true;
        }
    }
    else {
        gToggleVPressed = false;
    }

    float angleRad = glm::radians(gCarAngle);
    gCarPosition.x -= sin(angleRad) * gCarSpeed * gDeltaTime;
    gCarPosition.z -= cos(angleRad) * gCarSpeed * gDeltaTime;
}


void key_callback(GLFWwindow* w, int key, int scancode, int action, int mods) {
    if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS)
        glfwSetWindowShouldClose(w, true);
}
void framebuffer_size_callback(GLFWwindow* w, int width, int height) {
    gWindowWidth = width;
    gWindowHeight = height;
    glViewport(0, 0, width, height);
}

int main() {
    if (!glfwInit()) {
        std::cerr << "GLFW init fail!" << std::endl;
        return -1;
    }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    GLFWwindow* window = glfwCreateWindow(gWindowWidth, gWindowHeight, "GTA 6 Demo", nullptr, nullptr);
    if (!window) {
        std::cerr << "Window create fail!" << std::endl;
        glfwTerminate();
        return -1;
    }
    glfwMakeContextCurrent(window);
    glfwSetKeyCallback(window, key_callback);
    glfwSetFramebufferSizeCallback(window, framebuffer_size_callback);

    if (glewInit() != GLEW_OK) {
        std::cerr << "GLEW init fail!" << std::endl;
        return -1;
    }
    glEnable(GL_DEPTH_TEST);


    // glEnable(GL_CULL_FACE);
    // glCullFace(GL_BACK);


    glClearColor(0.1f, 0.1f, 0.2f, 1.f);


    initRetroFBO();
    initCabin();
    initGlass();
    initFrontPanel();
    initInstrumentPanel();
    Mesh gFloor = makePlane(50.f);
    initBobblehead();
    initSteeringWheel();


    unsigned int diffuseMap = loadTexture("res/asphaltdiffuse.jpg");
    unsigned int specularMap = loadTexture("res/asphaltdiffuse.jpg");
    unsigned int dashboardTexture = loadTexture("res/dashboard.png");


    unsigned int phongProg = createProgram(vertexSrc, fragmentSrc);
    unsigned int quadProg = createProgram(retroQuadVert, retroQuadFrag);
    unsigned int dashboardProg = createProgram(dashboardVertexSrc, dashboardFragmentSrc);

    const double targetFrameTime = 1.0 / 60.0;
    double lastTime = glfwGetTime();


    while (!glfwWindowShouldClose(window)) {
        float currentTime = (float)glfwGetTime();
        double deltaTime = currentTime - lastTime;
        gDeltaTime = currentTime - gLastFrame;
        gLastFrame = currentTime;
        glfwPollEvents();
        processCarControls(window);


        glm::mat4 cabinModel = glm::translate(glm::mat4(1.f), gCarPosition) *
            glm::rotate(glm::mat4(1.f), glm::radians(gCarAngle), glm::vec3(0, 1, 0));


        glm::vec3 spLocalPos = glm::vec3(0.0f, 1.0f, 0.0f); // Front of car
        glm::vec3 spPos = glm::vec3(cabinModel * glm::vec4(spLocalPos, 1.0f));
        glm::vec3 spLocalDir = glm::vec3(0.0f, 0.0f, -1.0f); // Forward direction
        glm::vec3 spDir = glm::normalize(glm::vec3(cabinModel * glm::vec4(spLocalDir, 0.0f)));


        glUseProgram(phongProg);
        glUniform3fv(glGetUniformLocation(phongProg, "spotLight.position"), 1, glm::value_ptr(spPos));
        glUniform3fv(glGetUniformLocation(phongProg, "spotLight.direction"), 1, glm::value_ptr(spDir));


        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, diffuseMap);
        glUniform1i(glGetUniformLocation(phongProg, "diffuseMap"), 0);

        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, specularMap);
        glUniform1i(glGetUniformLocation(phongProg, "specularMap"), 1);


        glm::vec4 camLocal = glm::vec4(0.f, 1.2f, 1.8f, 1.f);
        glm::vec3 camWorld = glm::vec3(cabinModel * camLocal);
        gCamera.Position = camWorld;
        glm::vec3 frontLocal = glm::vec3(0.f, 0.f, -1.f);
        glm::vec3 frontWorld = glm::normalize(glm::vec3(cabinModel * glm::vec4(frontLocal, 0.f)));
        gCamera.Front = frontWorld;
        gCamera.Up = glm::vec3(0.f, 1.f, 0.f);


        glBindFramebuffer(GL_FRAMEBUFFER, gFBO);
        glViewport(0, 0, gMirrorWidth, gMirrorHeight);
        glEnable(GL_DEPTH_TEST);
        glClearColor(0.1f, 0.1f, 0.2f, 1.f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        float carAngleRad = glm::radians(gCarAngle);
        glm::vec3 carForward = glm::vec3(-sin(carAngleRad), 0.f, -cos(carAngleRad));
        glm::vec3 rvPos = gCarPosition + (carForward * -5.5f) + glm::vec3(0.f, 1.0f, 0.f);
        glm::vec3 rvLook = rvPos - carForward;
        glm::mat4 rvView = glm::lookAt(rvPos, rvLook, glm::vec3(0, 1, 0));
        glm::mat4 rvProj = glm::perspective(glm::radians(60.f), (float)gMirrorWidth / gMirrorHeight, 0.1f, 100.f);


        {
            glm::mat4 model(1.f);
            drawMesh(phongProg, gFloor.VAO, gFloor.indexCount,
                model, rvView, rvProj,
                glm::vec4(1.f), false, true);
        }

        {
            drawMesh(phongProg, gCabinVAO, gCabinIndexCount,
                cabinModel, rvView, rvProj,
                glm::vec4(0.4f), false, false);
            drawMesh(phongProg, gPanelVAO, gPanelIndexCount,
                cabinModel, rvView, rvProj,
                glm::vec4(0.2f, 0.2f, 0.8f, 1.f), false, false);
            glm::mat4 windshieldModel = cabinModel * glm::translate(glm::mat4(1.f), glm::vec3(0.f, 1.0f, -0.4f));
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            drawMesh(phongProg, gGlassVAO, gGlassIndexCount,
                windshieldModel, rvView, rvProj,
                glm::vec4(0.6f, 0.7f, 1.f, 0.3f), true, false);
            glDisable(GL_BLEND);
        }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);


        int w, h;
        glfwGetFramebufferSize(window, &w, &h);
        glViewport(0, 0, w, h);
        glClearColor(0.1f, 0.1f, 0.2f, 1.f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        glm::mat4 view = gCamera.getViewMatrix();
        glm::mat4 proj = glm::perspective(glm::radians(60.f), (float)w / h, 0.1f, 100.f);


        {
            glm::mat4 model(1.f);
            drawMesh(phongProg, gFloor.VAO, gFloor.indexCount,
                model, view, proj,
                glm::vec4(1.f), false, true);
        }

        {
            drawMesh(phongProg, gCabinVAO, gCabinIndexCount,
                cabinModel, view, proj,
                glm::vec4(0.4f), false, false);
            drawMesh(phongProg, gPanelVAO, gPanelIndexCount,
                cabinModel, view, proj,
                glm::vec4(0.2f, 0.2f, 0.8f, 1.f), false, false);
            glm::mat4 windshieldModel = cabinModel * glm::translate(glm::mat4(1.f), glm::vec3(0.f, 1.0f, -0.4f));
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            drawMesh(phongProg, gGlassVAO, gGlassIndexCount,
                windshieldModel, view, proj,
                glm::vec4(0.6f, 0.7f, 1.f, 0.3f), true, false);
            glDisable(GL_BLEND);

            glm::mat4 frontPanelModel = cabinModel * glm::translate(glm::mat4(1.f), glm::vec3(0.f, 0.5f, -0.5f));
            drawMesh(phongProg, dPanelVAO, dPanelIndexCount,
                frontPanelModel, view, proj,
                glm::vec4(0.f, 0.f, 0.f, 1.f), false, false);
        }

        if (gShowSteeringWheel) {
            glm::vec3 steeringOffset(-1.0f, 0.6f, 0.2f);
            glm::mat4 steeringModel = cabinModel * glm::translate(glm::mat4(1.f), steeringOffset);
            steeringModel = glm::rotate(steeringModel, glm::radians(gWheelAngle), glm::vec3(0, 0, 1));
            steeringModel = glm::scale(steeringModel, glm::vec3(0.3f));
            drawMesh(phongProg, gSteeringWheelVAO, gSteeringWheelIndexCount,
                steeringModel, view, proj,
                glm::vec4(0.1f, 0.1f, 0.1f, 1.f), false, false);
        }

        float textureWidth = 498.0f;
        float textureHeight = 498.0f;
        float aspectRatio = textureWidth / textureHeight;

        Mesh dashboardQuad = createQuad(1.0f * aspectRatio, 1.0f);


        {
            glm::vec3 dashboardOffset(-0.1f, 0.55f, 0.2f);
            glm::mat4 dashboardModel = cabinModel * glm::translate(glm::mat4(1.f), dashboardOffset);
            dashboardModel = glm::scale(dashboardModel, glm::vec3(0.5f));

            glUseProgram(dashboardProg);
            glUniformMatrix4fv(glGetUniformLocation(dashboardProg, "model"), 1, GL_FALSE, glm::value_ptr(dashboardModel));
            glUniformMatrix4fv(glGetUniformLocation(dashboardProg, "view"), 1, GL_FALSE, glm::value_ptr(view));
            glUniformMatrix4fv(glGetUniformLocation(dashboardProg, "projection"), 1, GL_FALSE, glm::value_ptr(proj));

            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, dashboardTexture);
            glUniform1i(glGetUniformLocation(dashboardProg, "texture1"), 0);

            drawMesh(dashboardProg, dashboardQuad.VAO, dashboardQuad.indexCount,
                dashboardModel, view, proj,
                glm::vec4(1.f), false, true);
        }


        drawBobblehead(phongProg, cabinModel, view, proj, currentTime);


        glDisable(GL_DEPTH_TEST);
        glUseProgram(quadProg);
        glm::mat4 ortho = glm::ortho(-1.f, 1.f, -1.f, 1.f);
        glUniformMatrix4fv(glGetUniformLocation(quadProg, "ortho"),
            1, GL_FALSE, glm::value_ptr(ortho));
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, gFBOColorTex);
        glUniform1i(glGetUniformLocation(quadProg, "screenTex"), 0);
        glBindVertexArray(gRetroVAO);
        glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);
        glBindVertexArray(0);
        glEnable(GL_DEPTH_TEST);

        glfwSwapBuffers(window);
        glfwPollEvents();


        if (deltaTime < targetFrameTime) {
            std::this_thread::sleep_for(std::chrono::duration<double>(targetFrameTime - deltaTime));
        }

        lastTime = currentTime;
    }

    glfwTerminate();
    return 0;
}


