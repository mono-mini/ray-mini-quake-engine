#pragma once

#include <string>
#include <vector>
#include <utility>

#include "raylib.h"

struct MapLoadOptions
{
    bool swapYZ = true;       // Quake Z-up -> raylib Y-up
    bool flipWinding = false; // инвертировать нормали (обычно не нужно)
    float scale = 0.05f;      // Quake units -> метры
    float defaultTexSize = 64.0f;
};

struct MapBrushFace
{
    Vector3 p0{};
    Vector3 p1{};
    Vector3 p2{};
    std::string texture;
    float offsetX = 0.0f;
    float offsetY = 0.0f;
    float rotation = 0.0f;
    float scaleX = 1.0f;
    float scaleY = 1.0f;
};

struct MapBrush
{
    std::vector<MapBrushFace> faces;
};

struct MapEntity
{
    std::string classname;
    std::vector<std::pair<std::string, std::string>> properties;
    std::vector<MapBrush> brushes;

    std::string GetProperty(const std::string &key, const std::string &fallback = "") const;
    Vector3 GetVector3(const std::string &key, Vector3 fallback = {0, 0, 0}) const;
};

struct MapLight
{
    Vector3 position{};
    Vector3 color{1.0f, 1.0f, 1.0f};
    float intensity = 300.0f;
};

struct BrushCollider
{
    std::vector<Vector3> normals; // нормали плоскостей (мировые координаты, наружу)
    std::vector<float> dists;     // dot(normal, point) == dist
    BoundingBox bounds{};         // AABB для быстрого отсева
};

struct LoadedMap
{
    std::vector<Model> brushModels;
    std::vector<std::string> brushModelTextures;
    std::vector<MapEntity> entities;
    std::vector<Vector3> spawnPoints;
    std::vector<Vector3> lightPositions;
    std::vector<MapLight> lights;
    std::vector<BrushCollider> brushColliders;
};

LoadedMap LoadQuakeMap(const std::string &filePath, const MapLoadOptions &options);
void UnloadQuakeMap(LoadedMap &map);