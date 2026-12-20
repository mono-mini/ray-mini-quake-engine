#include <GL/glew.h>
#include "game.h"
#include "menu.h"
#include "map_loader.h"
#include "light_ssbo.h"
#include <algorithm>
#include <filesystem>
#include <raylib_camera_utils.hpp>
#include <raymath.h>
#include <unordered_map>

namespace fs = std::filesystem;

LightBufferSsbo lightSsbo;

namespace
{
    constexpr float stepHeight = 0.35f;
    constexpr float eyeHeight = 1.7f;
    constexpr float moveSpeed = 6.0f;
    constexpr float playerHalfWidth = 0.45f;
    Vector3 velocity = {0, 0, 0};
    LoadedMap map;
    std::vector<BrushCollider> brushColliders;
    Vector3 playerPos;
    Vector3 playerRot;
    BoundingBox player_size{
        Vector3{-playerHalfWidth, 0.0f, -playerHalfWidth},
        Vector3{playerHalfWidth, eyeHeight, playerHalfWidth}};
    Camera3D camera = {0};
    rlcam::Transform player{
        .position = {0.0f, 0.0f, 6.0f},
        .yaw = PI, // смотрим в -Z
        .pitch = 0.0f};

};

namespace
{
    Shader lightShader{};
    bool lightShaderLoaded = false;
    int lightPosLoc = -1;
    int viewPosLoc = -1;

    std::unordered_map<std::string, Texture2D> modTextures;
    Texture2D fallbackTex{};

    Texture2D GetFallbackTexture()
    {
        if (fallbackTex.id != 0)
            return fallbackTex;

        Image img = GenImageChecked(64, 64, 16, 16, MAGENTA, BLACK);
        fallbackTex = LoadTextureFromImage(img);
        UnloadImage(img);
        SetTextureWrap(fallbackTex, TEXTURE_WRAP_REPEAT);
        SetTextureFilter(fallbackTex, TEXTURE_FILTER_POINT);
        return fallbackTex;
    }

    Texture2D GetOrLoadModTexture(const std::string &mod, const std::string &texName)
    {
        const std::string key = mod + ":" + texName;
        if (auto it = modTextures.find(key); it != modTextures.end())
            return it->second;

        const fs::path modPath(mod);
        const fs::path cleanName = fs::path(texName).filename();
        const std::string exts[] = {".png", ".jpg", ".jpeg", ".tga", ".bmp"};

        Texture2D loaded{};
        for (const auto &ext : exts)
        {
            const fs::path candidates[] = {
                modPath / "textures" / (texName + ext),
                modPath / "textures" / (cleanName.string() + ext),
            };

            for (const auto &p : candidates)
            {
                if (!fs::exists(p))
                    continue;
                Image img = LoadImage(p.string().c_str());
                if (img.data != nullptr)
                {
                    loaded = LoadTextureFromImage(img);
                    UnloadImage(img);
                    SetTextureWrap(loaded, TEXTURE_WRAP_REPEAT);
                    SetTextureFilter(loaded, TEXTURE_FILTER_POINT);
                    break;
                }
            }
            if (loaded.id != 0)
                break;
        }

        if (loaded.id == 0)
        {
            const fs::path fallbackPath = modPath / "wall.png";
            if (fs::exists(fallbackPath))
            {
                Image img = LoadImage(fallbackPath.string().c_str());
                if (img.data != nullptr)
                {
                    loaded = LoadTextureFromImage(img);
                    UnloadImage(img);
                    SetTextureWrap(loaded, TEXTURE_WRAP_REPEAT);
                    SetTextureFilter(loaded, TEXTURE_FILTER_POINT);
                }
            }
        }

        if (loaded.id == 0)
        {
            TraceLog(LOG_WARNING, "TEX: '%s' not found in %s/textures, using checkerboard", texName.c_str(), mod.c_str());
            loaded = GetFallbackTexture();
        }
        else
        {
            TraceLog(LOG_INFO, "TEX: '%s' -> id=%u", texName.c_str(), loaded.id);
        }

        modTextures[key] = loaded;
        return loaded;
    }

    void UnloadModTextures()
    {
        for (auto &[_, tex] : modTextures)
        {
            if (tex.id != 0 && tex.id != fallbackTex.id)
                UnloadTexture(tex);
        }
        modTextures.clear();

        if (fallbackTex.id != 0)
        {
            UnloadTexture(fallbackTex);
            fallbackTex = {};
        }
    }
}

static bool BoxIntersectsBrush(const BoundingBox &box, const BrushCollider &brush)
{
    // Быстрый отсев по AABB браша
    if (!CheckCollisionBoxes(box, brush.bounds))
        return false;

    const Vector3 corners[8] = {
        {box.min.x, box.min.y, box.min.z},
        {box.min.x, box.min.y, box.max.z},
        {box.min.x, box.max.y, box.min.z},
        {box.min.x, box.max.y, box.max.z},
        {box.max.x, box.min.y, box.min.z},
        {box.max.x, box.min.y, box.max.z},
        {box.max.x, box.max.y, box.min.z},
        {box.max.x, box.max.y, box.max.z},
    };

    for (size_t i = 0; i < brush.normals.size(); ++i)
    {
        const Vector3 &n = brush.normals[i];
        const float d = brush.dists[i];

        bool anyInside = false;
        for (const Vector3 &c : corners)
        {
            if (Vector3DotProduct(n, c) <= d + 1e-4f)
            {
                anyInside = true;
                break;
            }
        }
        if (!anyInside)
            return false; // все вершины снаружи этой плоскости → объекты разделены
    }

    return true;
}

static bool CollidesWithMap(const BoundingBox &box)
{
    for (const BrushCollider &b : brushColliders)
    {
        if (BoxIntersectsBrush(box, b))
            return true;
    }
    return false;
}

static BoundingBox MakePlayerBox(Vector3 feetPos)
{
    return BoundingBox{
        Vector3{feetPos.x - playerHalfWidth, feetPos.y, feetPos.z - playerHalfWidth},
        Vector3{feetPos.x + playerHalfWidth, feetPos.y + eyeHeight, feetPos.z + playerHalfWidth},
    };
}

static bool TryStepUp(float dx, float dz)
{
    const Vector3 start = player.position;

    // 1. Поднимаемся на stepHeight
    Vector3 raised = start;
    raised.y += stepHeight;
    if (CollidesWithMap(MakePlayerBox(raised)))
        return false;

    // 2. Сдвигаемся по X
    if (dx != 0.0f)
    {
        raised.x += dx;
        if (CollidesWithMap(MakePlayerBox(raised)))
            return false;
    }
    // 3. Сдвигаемся по Z
    if (dz != 0.0f)
    {
        raised.z += dz;
        if (CollidesWithMap(MakePlayerBox(raised)))
            return false;
    }

    // 4. Опускаемся вниз, пока не упрёмся (не больше stepHeight)
    Vector3 landed = raised;
    constexpr float dropStep = 0.02f;
    float dropped = 0.0f;
    while (dropped < stepHeight)
    {
        Vector3 test = landed;
        test.y -= dropStep;
        if (CollidesWithMap(MakePlayerBox(test)))
            break;
        landed = test;
        dropped += dropStep;
    }

    // Принимаем позицию
    player.position = landed;
    return true;
}

static std::vector<BoundingBox> BuildBrushBounds(const LoadedMap &m)
{
    std::vector<BoundingBox> out;
    out.reserve(m.brushModels.size());

    for (const Model &model : m.brushModels)
    {
        if (model.meshCount <= 0 || model.meshes == nullptr)
            continue;

        BoundingBox box = GetMeshBoundingBox(model.meshes[0]);
        for (int i = 1; i < model.meshCount; ++i)
        {
            const BoundingBox mb = GetMeshBoundingBox(model.meshes[i]);
            box.min.x = std::min(box.min.x, mb.min.x);
            box.min.y = std::min(box.min.y, mb.min.y);
            box.min.z = std::min(box.min.z, mb.min.z);
            box.max.x = std::max(box.max.x, mb.max.x);
            box.max.y = std::max(box.max.y, mb.max.y);
            box.max.z = std::max(box.max.z, mb.max.z);
        }
        out.push_back(box);
    }

    return out;
}

// Проверка столкновения игрока при сдвиге по оси X на deltaX
static bool CollidesOnX(float deltaX)
{
    Vector3 nextPos = player.position;
    nextPos.x += deltaX;
    return CollidesWithMap(MakePlayerBox(nextPos));
}

// Проверка столкновения игрока при сдвиге по оси Z на deltaZ
static bool CollidesOnZ(float deltaZ)
{
    Vector3 nextPos = player.position;
    nextPos.z += deltaZ;
    return CollidesWithMap(MakePlayerBox(nextPos));
}

// Проверка столкновения игрока при сдвиге по оси Y на deltaY (для будущего прыжка/гравитации)
static bool CollidesOnY(float deltaY)
{
    Vector3 nextPos = player.position;
    nextPos.y += deltaY;
    return CollidesWithMap(MakePlayerBox(nextPos));
}

// Универсальная проверка по произвольной оси (0=X, 1=Y, 2=Z)
static bool CollidesOnAxis(int axis, float delta)
{
    Vector3 nextPos = player.position;
    switch (axis)
    {
    case 0:
        nextPos.x += delta;
        break;
    case 1:
        nextPos.y += delta;
        break;
    case 2:
        nextPos.z += delta;
        break;
    default:
        return false;
    }
    return CollidesWithMap(MakePlayerBox(nextPos));
}

// Разрешение движения по всем осям с раздельной проверкой (slide-коллизия).
// Возвращает фактически применённое смещение.
static Vector3 MoveWithCollision(Vector3 delta)
{
    Vector3 applied{0.0f, 0.0f, 0.0f};

    // --- X ---
    if (delta.x != 0.0f)
    {
        if (!CollidesOnX(delta.x))
        {
            player.position.x += delta.x;
            applied.x = delta.x;
        }
        else if (TryStepUp(delta.x, 0.0f))
        {
            applied.x = delta.x;
        }
    }

    // --- Y ---
    if (delta.y != 0.0f && !CollidesOnY(delta.y))
    {
        player.position.y += delta.y;
        applied.y = delta.y;
    }

    // --- Z ---
    if (delta.z != 0.0f)
    {
        if (!CollidesOnZ(delta.z))
        {
            player.position.z += delta.z;
            applied.z = delta.z;
        }
        else if (TryStepUp(0.0f, delta.z))
        {
            applied.z = delta.z;
        }
    }

    return applied;
}

static std::vector<GpuLight> BuildGpuLights(const LoadedMap &m, const MapLoadOptions &opts)
{
    std::vector<GpuLight> out;
    out.reserve(m.lights.size());

    for (const MapLight &src : m.lights)
    {
        // Для Quake/TrenchBroom значения 260..420 в юнитах карты удобно перевести в метры/единицы сцены
        const float radius = std::max(src.intensity * opts.scale * 1.25f, 2.0f);
        const float power = std::clamp(src.intensity / 300.0f, 0.25f, 3.0f);

        out.push_back(GpuLight{
            {src.position.x, src.position.y, src.position.z},
            radius,
            {src.color.x, src.color.y, src.color.z},
            power,
        });
    }

    return out;
}

int game_init(const std::string &mod, int complexityIndex, const std::string &complexityLabel, std::string levelName)
{
    UnloadQuakeMap(map);

    MapLoadOptions mapOpts{};
    map = LoadQuakeMap(mod + "/maps/" + levelName, mapOpts);

    player.position = !map.spawnPoints.empty()
                          ? map.spawnPoints.front()
                          : Vector3{0.0f, 0.0f, 6.0f};
    player.yaw = PI;
    player.pitch = 0.0f;

    camera = player.toCamera3D(75.0f, eyeHeight);

    (void)complexityIndex;
    (void)complexityLabel;

    if (!lightShaderLoaded)
    {
        lightShader = LoadShader("lighting.vs", "lighting.fs");
        lightShader.locs[SHADER_LOC_MATRIX_MVP] = GetShaderLocation(lightShader, "mvp");
        lightShader.locs[SHADER_LOC_MATRIX_MODEL] = GetShaderLocation(lightShader, "matModel");
        lightShader.locs[SHADER_LOC_MATRIX_NORMAL] = GetShaderLocation(lightShader, "matNormal");
        lightShader.locs[SHADER_LOC_VECTOR_VIEW] = GetShaderLocation(lightShader, "viewPos");
        lightShader.locs[SHADER_LOC_MAP_ALBEDO] = GetShaderLocation(lightShader, "texture0");
        lightShader.locs[SHADER_LOC_COLOR_AMBIENT] = GetShaderLocation(lightShader, "ambientColor");

        viewPosLoc = lightShader.locs[SHADER_LOC_VECTOR_VIEW];

        Vector4 ambient = {0.15f, 0.15f, 0.18f, 1.0f};
        SetShaderValue(lightShader, lightShader.locs[SHADER_LOC_COLOR_AMBIENT], &ambient, SHADER_UNIFORM_VEC4);
        lightShaderLoaded = true;
    }

    lightSsbo.Upload(BuildGpuLights(map, mapOpts));

    for (size_t mIdx = 0; mIdx < map.brushModels.size(); ++mIdx)
    {
        Model &model = map.brushModels[mIdx];
        std::string texName = (mIdx < map.brushModelTextures.size()) ? map.brushModelTextures[mIdx] : "default";
        Texture2D tex = GetOrLoadModTexture(mod, texName);

        for (int i = 0; i < model.materialCount; ++i)
        {
            model.materials[i].shader = lightShader;
            model.materials[i].maps[MATERIAL_MAP_ALBEDO].color = WHITE;
            if (tex.id != 0)
                SetMaterialTexture(&model.materials[i], MATERIAL_MAP_ALBEDO, tex);
        }
    }

    brushColliders = map.brushColliders;
    player_size = MakePlayerBox(player.position);

    return 0;
}

int game_update_and_draw(STATUS &status, bool &isButtonsMenu, int width, int height,
                         bool &running, const settings &sett, float sens)
{
    float dt = GetFrameTime();

    Vector3 move{0.0f, 0.0f, 0.0f};
    const Vector3 fwd = player.flatForward();
    const Vector3 right = player.right();

    const Vector2 mouseDelta = GetMouseDelta();
    player.addAngles(-mouseDelta.x * sens, -mouseDelta.y * sens);

    constexpr float maxPitch = 1.45f;
    if (player.pitch > maxPitch)
        player.pitch = maxPitch;
    if (player.pitch < -maxPitch)
        player.pitch = -maxPitch;

    constexpr float gravity = -20.0f;
    constexpr float jumpSpeed = 8.0f;
    constexpr float groundAccel = 12.0f; // как быстро набираем скорость на земле
    constexpr float airAccel = 0.5f;     // как быстро меняем скорость в воздухе (почти никак)
    constexpr float groundFriction = 10.0f;

    // Горизонтальное движение
    Vector3 wishDir{0.0f, 0.0f, 0.0f};
    if (IsKeyDown(KEY_W))
        wishDir = Vector3Add(wishDir, fwd);
    if (IsKeyDown(KEY_S))
        wishDir = Vector3Subtract(wishDir, fwd);
    if (IsKeyDown(KEY_D))
        wishDir = Vector3Add(wishDir, right);
    if (IsKeyDown(KEY_A))
        wishDir = Vector3Subtract(wishDir, right);
    if (Vector3LengthSqr(wishDir) > 0.0001f)
        wishDir = Vector3Normalize(wishDir);

    const bool onGround = CollidesOnY(-0.05f);

    Vector3 horizVel{velocity.x, 0.0f, velocity.z};
    const Vector3 wishVel = Vector3Scale(wishDir, moveSpeed);

    if (onGround)
    {
        // На земле: трение + разгон к желаемой скорости
        const float speed = Vector3Length(horizVel);
        if (speed > 0.01f)
        {
            const float drop = speed * groundFriction * dt;
            const float newSpeed = std::max(speed - drop, 0.0f);
            horizVel = Vector3Scale(horizVel, newSpeed / speed);
        }
        // Разгон к wishVel
        const Vector3 diff = Vector3Subtract(wishVel, horizVel);
        horizVel = Vector3Add(horizVel, Vector3Scale(diff, std::min(groundAccel * dt, 1.0f)));
    }
    else
    {
        // В воздухе: только слабая коррекция, инерция сохраняется
        const Vector3 diff = Vector3Subtract(wishVel, horizVel);
        horizVel = Vector3Add(horizVel, Vector3Scale(diff, std::min(airAccel * dt, 1.0f)));
    }

    velocity.x = horizVel.x;
    velocity.z = horizVel.z;

    if (IsKeyDown(KEY_SPACE) && onGround)
        velocity.y = jumpSpeed;

    // Гравитация
    velocity.y += gravity * dt;

    const Vector3 delta = Vector3Scale(velocity, dt);
    const Vector3 applied = MoveWithCollision(delta);

    // Если по Y упёрлись — гасим вертикальную скорость
    if (delta.y != 0.0f && applied.y == 0.0f)
        velocity.y = 0.0f;

    // Если по X/Z упёрлись — гасим соответствующую компоненту
    if (delta.x != 0.0f && applied.x == 0.0f)
        velocity.x = 0.0f;
    if (delta.z != 0.0f && applied.z == 0.0f)
        velocity.z = 0.0f;

    player_size = MakePlayerBox(player.position);
    player.applyTo(camera, eyeHeight);

    if (lightShaderLoaded)
    {
        if (viewPosLoc >= 0)
            SetShaderValue(lightShader, viewPosLoc, &camera.position, SHADER_UNIFORM_VEC3);
        if (lightSsbo.bufferId != 0)
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, lightSsbo.bufferId);
    }

    BeginMode3D(camera);
    for (const Model &m : map.brushModels)
    {
        DrawModel(m, {0.0f, 0.0f, 0.0f}, 1.0f, WHITE);
    }
    EndMode3D();
    return 0;
}

int game_ready()
{
    DisableCursor();
    return 0;
}

void game_unload()
{
    brushColliders.clear();
    lightSsbo.Destroy();
    UnloadQuakeMap(map);
    UnloadModTextures();
}
