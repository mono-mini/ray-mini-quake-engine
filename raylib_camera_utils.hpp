#pragma once

#include "raylib.h"

namespace rlcam
{

    struct Transform
    {
        Vector3 position{0.0f, 0.0f, 0.0f};
        float yaw = 0.0f;   // радианы: поворот вокруг Y
        float pitch = 0.0f; // радианы: наклон вверх/вниз

        Vector3 forward() const;
        Vector3 flatForward() const;
        Vector3 right(Vector3 up = {0.0f, 1.0f, 0.0f}) const;

        void setAngles(float newYaw, float newPitch);
        void addAngles(float deltaYaw, float deltaPitch);

        void applyTo(Camera3D &camera, float eyeOffsetY = 0.0f, float targetDist = 1.0f) const;

        Camera3D toCamera3D(float fovy = 75.0f,
                            float eyeOffsetY = 0.0f,
                            Vector3 up = {0.0f, 1.0f, 0.0f}) const;

        static Transform fromCamera3D(const Camera3D &camera, float eyeOffsetY = 0.0f);
    };

} // namespace rlcamm