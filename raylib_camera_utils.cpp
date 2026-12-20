#include "raylib_camera_utils.hpp"

#include "raymath.h"
#include <algorithm>
#include <cmath>

namespace rlcam
{

    Vector3 Transform::forward() const
    {
        const float cosPitch = std::cos(pitch);
        return Vector3{
            cosPitch * std::sin(yaw),
            std::sin(pitch),
            cosPitch * std::cos(yaw)};
    }

    Vector3 Transform::flatForward() const
    {
        return Vector3Normalize(Vector3{std::sin(yaw), 0.0f, std::cos(yaw)});
    }

    Vector3 Transform::right(Vector3 up) const
    {
        return Vector3Normalize(Vector3CrossProduct(flatForward(), up));
    }

    void Transform::setAngles(float newYaw, float newPitch)
    {
        yaw = newYaw;
        pitch = newPitch;
    }

    void Transform::addAngles(float deltaYaw, float deltaPitch)
    {
        yaw += deltaYaw;
        pitch += deltaPitch;
    }

    void Transform::applyTo(Camera3D &camera, float eyeOffsetY, float targetDist) const
    {
        const Vector3 eye{position.x, position.y + eyeOffsetY, position.z};
        camera.position = eye;
        camera.target = Vector3Add(eye, Vector3Scale(forward(), targetDist));
    }

    Camera3D Transform::toCamera3D(float fovy, float eyeOffsetY, Vector3 up) const
    {
        Camera3D cam{};
        cam.up = up;
        cam.fovy = fovy;
        cam.projection = CAMERA_PERSPECTIVE;
        applyTo(cam, eyeOffsetY);
        return cam;
    }

    Transform Transform::fromCamera3D(const Camera3D &camera, float eyeOffsetY)
    {
        const Vector3 dir = Vector3Normalize(Vector3Subtract(camera.target, camera.position));
        Transform t{};
        t.position = Vector3{camera.position.x, camera.position.y - eyeOffsetY, camera.position.z};
        t.yaw = std::atan2(dir.x, dir.z);
        t.pitch = std::asin(std::clamp(dir.y, -1.0f, 1.0f));
        return t;
    }

} // namespace rlcam