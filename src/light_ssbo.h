#pragma once

#include <GL/glew.h>
#include "raylib.h"

#include <algorithm>
#include <cstdint>
#include <vector>

struct GpuLight
{
    float pos[3];
    float radius;
    float color[3];
    float intensity;
};

struct LightSsboHeader
{
    uint32_t count = 0;
    uint32_t pad[3] = {0, 0, 0};
};

static_assert(sizeof(GpuLight) == 32, "GpuLight must match std430 vec4+vec4");
static_assert(sizeof(LightSsboHeader) == 16, "LightSsboHeader must be 16 bytes");

class LightBufferSsbo
{
public:
    GLuint bufferId = 0;
    size_t capacity = 0;
    bool glewReady = false;
    bool glewTried = false;

    bool EnsureGlew()
    {
        if (glewReady)
            return true;
        if (glewTried)
            return false;

        glewTried = true;
        glewExperimental = GL_TRUE;
        GLenum err = glewInit();
        // На Core-профиле Mesa glewInit иногда выставляет GL_INVALID_ENUM — сбрасываем
        while (glGetError() != GL_NO_ERROR)
        {
        }

        if (err != GLEW_OK && err != GLEW_ERROR_NO_GLX_DISPLAY)
        {
            TraceLog(LOG_ERROR, "SSBO: glewInit failed: %s", reinterpret_cast<const char *>(glewGetErrorString(err)));
            return false;
        }

        const bool hasSsbo = GLEW_ARB_shader_storage_buffer_object || GLEW_VERSION_4_3 || GLEW_VERSION_4_6;
        if (!hasSsbo)
        {
            TraceLog(LOG_ERROR, "SSBO: shader_storage_buffer_object not supported");
            return false;
        }

        glewReady = true;
        return true;
    }

    void Bind(GLuint binding = 0) const
    {
        if (bufferId != 0)
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, binding, bufferId);
    }

    void Upload(const std::vector<GpuLight> &lights)
    {
        if (!EnsureGlew())
            return;

        if (bufferId == 0)
            glGenBuffers(1, &bufferId);

        const size_t headerBytes = sizeof(LightSsboHeader);
        const size_t dataBytes = lights.size() * sizeof(GpuLight);

        glBindBuffer(GL_SHADER_STORAGE_BUFFER, bufferId);
        if (lights.size() > capacity)
        {
            capacity = std::max<size_t>(lights.size() * 2, 64);
            glBufferData(GL_SHADER_STORAGE_BUFFER,
                         static_cast<GLsizeiptr>(headerBytes + capacity * sizeof(GpuLight)),
                         nullptr,
                         GL_DYNAMIC_DRAW);
        }

        LightSsboHeader hdr{static_cast<uint32_t>(lights.size()), {0, 0, 0}};
        glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0,
                        static_cast<GLsizeiptr>(headerBytes), &hdr);
        if (!lights.empty())
        {
            glBufferSubData(GL_SHADER_STORAGE_BUFFER,
                            static_cast<GLsizeiptr>(headerBytes),
                            static_cast<GLsizeiptr>(dataBytes),
                            lights.data());
        }

        glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, bufferId);

        TraceLog(LOG_INFO, "SSBO: uploaded %zu lights (id=%u)", lights.size(), bufferId);
    }

    void Destroy()
    {
        if (bufferId != 0)
        {
            glDeleteBuffers(1, &bufferId);
            bufferId = 0;
            capacity = 0;
        }
    }
};