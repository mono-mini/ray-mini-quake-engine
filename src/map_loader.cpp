#include "map_loader.h"
#include "raymath.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace
{

    struct Plane
    {
        Vector3 normal;
        float dist; // dot(normal, x) == dist
    };

    static std::string Trim(const std::string &s)
    {
        size_t start = 0;
        while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start])))
            ++start;
        size_t end = s.size();
        while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1])))
            --end;
        return s.substr(start, end - start);
    }

    static Vector3 ParseColorString(const std::string &value, Vector3 fallback = {1.0f, 1.0f, 1.0f})
    {
        if (value.empty())
            return fallback;

        std::istringstream iss(value);
        Vector3 c = fallback;
        if (!(iss >> c.x >> c.y >> c.z))
            return fallback;

        if (c.x > 1.0f || c.y > 1.0f || c.z > 1.0f)
        {
            c.x /= 255.0f;
            c.y /= 255.0f;
            c.z /= 255.0f;
        }

        c.x = std::clamp(c.x, 0.0f, 1.0f);
        c.y = std::clamp(c.y, 0.0f, 1.0f);
        c.z = std::clamp(c.z, 0.0f, 1.0f);
        return c;
    }

    static std::vector<std::string> TokenizeMap(const std::string &content)
    {
        std::vector<std::string> tokens;
        std::string current;
        bool inQuotes = false;

        for (size_t i = 0; i < content.size(); ++i)
        {
            char c = content[i];

            // Комментарии // до конца строки
            if (!inQuotes && c == '/' && i + 1 < content.size() && content[i + 1] == '/')
            {
                if (!current.empty())
                {
                    tokens.push_back(current);
                    current.clear();
                }
                while (i < content.size() && content[i] != '\n')
                    ++i;
                continue;
            }

            if (c == '"')
            {
                if (inQuotes)
                {
                    tokens.push_back(current);
                    current.clear();
                    inQuotes = false;
                }
                else
                {
                    if (!current.empty())
                    {
                        tokens.push_back(current);
                        current.clear();
                    }
                    inQuotes = true;
                }
                continue;
            }

            if (inQuotes)
            {
                current.push_back(c);
                continue;
            }

            if (std::isspace(static_cast<unsigned char>(c)))
            {
                if (!current.empty())
                {
                    tokens.push_back(current);
                    current.clear();
                }
            }
            else if (c == '{' || c == '}' || c == '(' || c == ')' || c == '[' || c == ']')
            {
                if (!current.empty())
                {
                    tokens.push_back(current);
                    current.clear();
                }
                tokens.push_back(std::string(1, c));
            }
            else
            {
                current.push_back(c);
            }
        }

        if (!current.empty())
            tokens.push_back(current);
        return tokens;
    }

    static Vector3 ToRaylibCoords(Vector3 v, const MapLoadOptions &opts)
    {
        if (opts.swapYZ)
        {
            // Quake: X right, Y forward, Z up -> raylib: X right, Y up, Z backward
            v = {v.x, v.z, -v.y};
        }
        return Vector3Scale(v, opts.scale);
    }

    // Вычисляет центр браша как среднее всех вершин граней.
    // Нужен для автоматической ориентации нормалей наружу.
    static Vector3 ComputeBrushCenter(const MapBrush &brush, const MapLoadOptions &opts)
    {
        Vector3 center{0, 0, 0};
        int count = 0;
        for (const auto &f : brush.faces)
        {
            center = Vector3Add(center, ToRaylibCoords(f.p0, opts));
            center = Vector3Add(center, ToRaylibCoords(f.p1, opts));
            center = Vector3Add(center, ToRaylibCoords(f.p2, opts));
            count += 3;
        }
        if (count > 0)
            center = Vector3Scale(center, 1.0f / static_cast<float>(count));
        return center;
    }

    // Строит плоскость грани и автоматически ориентирует нормаль наружу
    // (в сторону от центра браша). Это устраняет зависимость от порядка
    // точек в Quake-строке и от флага flipWinding.
    static Plane PlaneFromFace(const MapBrushFace &face, const MapLoadOptions &opts, const Vector3 &brushCenter)
    {
        Vector3 a = ToRaylibCoords(face.p0, opts);
        Vector3 b = ToRaylibCoords(face.p1, opts);
        Vector3 c = ToRaylibCoords(face.p2, opts);

        Vector3 ab = Vector3Subtract(b, a);
        Vector3 ac = Vector3Subtract(c, a);
        Vector3 n = Vector3CrossProduct(ab, ac);

        float lenSqr = Vector3LengthSqr(n);
        if (lenSqr < 1e-12f)
            return {{0, 1, 0}, 0.0f}; // вырожденная грань

        n = Vector3Scale(n, 1.0f / std::sqrt(lenSqr));

        if (opts.flipWinding)
            n = Vector3Negate(n);

        float d = Vector3DotProduct(n, a);

        // Автокоррекция: центр браша должен быть "внутри" (dot <= dist).
        // Если центр снаружи — нормаль смотрит внутрь, инвертируем.
        if (Vector3DotProduct(n, brushCenter) > d + 1e-3f)
        {
            n = Vector3Negate(n);
            d = -d;
        }

        return {n, d};
    }

    static std::vector<Vector3> ClipPolygonByPlane(const std::vector<Vector3> &poly, const Plane &plane)
    {
        const float EPS = 1e-4f;
        std::vector<Vector3> out;
        if (poly.empty())
            return out;

        for (size_t i = 0; i < poly.size(); ++i)
        {
            Vector3 a = poly[i];
            Vector3 b = poly[(i + 1) % poly.size()];

            float da = Vector3DotProduct(plane.normal, a) - plane.dist;
            float db = Vector3DotProduct(plane.normal, b) - plane.dist;

            bool aIn = da <= EPS;
            bool bIn = db <= EPS;

            if (aIn && bIn)
            {
                out.push_back(b);
            }
            else if (aIn && !bIn)
            {
                float t = da / (da - db);
                out.push_back(Vector3Lerp(a, b, t));
            }
            else if (!aIn && bIn)
            {
                float t = da / (da - db);
                out.push_back(Vector3Lerp(a, b, t));
                out.push_back(b);
            }
        }
        return out;
    }

    static Vector2 ComputeBoxUV(Vector3 pos, Vector3 normal, const MapBrushFace &face, const MapLoadOptions &opts)
    {
        float invScale = (opts.scale > 0.0f) ? (1.0f / opts.scale) : 1.0f;
        Vector3 mapPos = Vector3Scale(pos, invScale);

        float ax = std::fabs(normal.x);
        float ay = std::fabs(normal.y);
        float az = std::fabs(normal.z);

        float u = 0.0f, v = 0.0f;
        if (ay >= ax && ay >= az)
        {
            u = mapPos.x;
            v = mapPos.z;
        }
        else if (ax >= ay && ax >= az)
        {
            u = mapPos.z;
            v = mapPos.y;
        }
        else
        {
            u = mapPos.x;
            v = mapPos.y;
        }

        float sx = (face.scaleX != 0.0f) ? face.scaleX : 1.0f;
        float sy = (face.scaleY != 0.0f) ? face.scaleY : 1.0f;

        u = (u / sx + face.offsetX) / opts.defaultTexSize;
        v = (v / sy + face.offsetY) / opts.defaultTexSize;
        return {u, v};
    }

    static bool IsUtilityTexture(const std::string &tex)
    {
        return tex.empty() || tex == "skip" || tex == "clip" || tex == "nodraw" || tex == "trigger";
    }

    static std::string PickBrushTexture(const MapBrush &brush)
    {
        for (const auto &face : brush.faces)
        {
            if (!IsUtilityTexture(face.texture))
                return face.texture;
        }
        for (const auto &face : brush.faces)
        {
            if (!face.texture.empty())
                return face.texture;
        }
        return "default";
    }

    // Строит меш браша: для каждой грани отсекает большую плоскость
    // всеми остальными плоскостями браша, получает выпуклый полигон,
    // триангулирует веером.
    static Model BuildBrushModel(const MapBrush &brush, const MapLoadOptions &opts)
    {
        Model model = {0};
        if (brush.faces.size() < 4)
            return model;

        const Vector3 brushCenter = ComputeBrushCenter(brush, opts);

        std::vector<Plane> planes;
        planes.reserve(brush.faces.size());
        for (const auto &f : brush.faces)
            planes.push_back(PlaneFromFace(f, opts, brushCenter));

        std::vector<Vector3> positions;
        std::vector<Vector3> normals;
        std::vector<Vector2> texcoords;

        for (size_t i = 0; i < brush.faces.size(); ++i)
        {
            const Plane &p = planes[i];
            const MapBrushFace &face = brush.faces[i];

            // Строим большой квадрат в плоскости грани
            Vector3 up = (std::fabs(p.normal.y) < 0.99f) ? Vector3{0, 1, 0} : Vector3{1, 0, 0};
            Vector3 tangent = Vector3Normalize(Vector3CrossProduct(up, p.normal));
            Vector3 bitangent = Vector3CrossProduct(p.normal, tangent);
            Vector3 center = Vector3Scale(p.normal, p.dist);

            const float R = 4096.0f;
            std::vector<Vector3> poly = {
                Vector3Add(center, Vector3Scale(Vector3Add(tangent, bitangent), R)),
                Vector3Add(center, Vector3Scale(Vector3Add(Vector3Negate(tangent), bitangent), R)),
                Vector3Add(center, Vector3Scale(Vector3Add(Vector3Negate(tangent), Vector3Negate(bitangent)), R)),
                Vector3Add(center, Vector3Scale(Vector3Add(tangent, Vector3Negate(bitangent)), R))};

            // Отсекаем всеми остальными плоскостями
            for (size_t j = 0; j < planes.size(); ++j)
            {
                if (i == j)
                    continue;
                poly = ClipPolygonByPlane(poly, planes[j]);
                if (poly.size() < 3)
                    break;
            }

            if (poly.size() < 3)
            {
                TraceLog(LOG_DEBUG, "MAP: face %zu clipped to %zu verts", i, poly.size());
                continue;
            }

            // Проверка на вырожденность (площадь)
            float area = 0.0f;
            for (size_t k = 0; k < poly.size(); ++k)
            {
                const Vector3 &p0 = poly[k];
                const Vector3 &p1 = poly[(k + 1) % poly.size()];
                area += Vector3DotProduct(Vector3CrossProduct(p0, p1), p.normal);
            }
            if (std::fabs(area) < 1e-6f)
            {
                TraceLog(LOG_DEBUG, "MAP: face %zu degenerate (area=%.6f)", i, area);
                continue;
            }

            // Триангуляция веером
            for (size_t k = 1; k + 1 < poly.size(); ++k)
            {
                Vector3 v0 = poly[0];
                Vector3 v1 = poly[k];
                Vector3 v2 = poly[k + 1];

                // Гарантируем, что нормаль треугольника совпадает с нормалью грани
                Vector3 triNormal = Vector3CrossProduct(Vector3Subtract(v1, v0), Vector3Subtract(v2, v0));
                if (Vector3DotProduct(triNormal, p.normal) < 0.0f)
                    std::swap(v1, v2);

                positions.push_back(v0);
                positions.push_back(v1);
                positions.push_back(v2);

                normals.push_back(p.normal);
                normals.push_back(p.normal);
                normals.push_back(p.normal);

                texcoords.push_back(ComputeBoxUV(v0, p.normal, face, opts));
                texcoords.push_back(ComputeBoxUV(v1, p.normal, face, opts));
                texcoords.push_back(ComputeBoxUV(v2, p.normal, face, opts));
            }
        }

        if (positions.empty())
            return model;

        Mesh mesh = {0};
        mesh.vertexCount = static_cast<int>(positions.size());
        mesh.triangleCount = mesh.vertexCount / 3;

        mesh.vertices = static_cast<float *>(MemAlloc(mesh.vertexCount * 3 * sizeof(float)));
        mesh.normals = static_cast<float *>(MemAlloc(mesh.vertexCount * 3 * sizeof(float)));
        mesh.texcoords = static_cast<float *>(MemAlloc(mesh.vertexCount * 2 * sizeof(float)));

        for (int i = 0; i < mesh.vertexCount; ++i)
        {
            mesh.vertices[i * 3 + 0] = positions[i].x;
            mesh.vertices[i * 3 + 1] = positions[i].y;
            mesh.vertices[i * 3 + 2] = positions[i].z;

            mesh.normals[i * 3 + 0] = normals[i].x;
            mesh.normals[i * 3 + 1] = normals[i].y;
            mesh.normals[i * 3 + 2] = normals[i].z;

            mesh.texcoords[i * 2 + 0] = texcoords[i].x;
            mesh.texcoords[i * 2 + 1] = texcoords[i].y;
        }

        UploadMesh(&mesh, false);
        model = LoadModelFromMesh(mesh);
        return model;
    }

    // Строит коллайдер браша: плоскости с нормалями наружу + AABB для отсева.
    static BrushCollider BuildBrushCollider(const MapBrush &brush, const MapLoadOptions &opts)
    {
        BrushCollider c;
        c.bounds = {{1e30f, 1e30f, 1e30f}, {-1e30f, -1e30f, -1e30f}};

        if (brush.faces.empty())
            return c;

        const Vector3 brushCenter = ComputeBrushCenter(brush, opts);

        for (const auto &f : brush.faces)
        {
            Plane p = PlaneFromFace(f, opts, brushCenter);

            c.normals.push_back(p.normal);
            c.dists.push_back(p.dist);

            // Расширяем AABB по трём точкам грани
            Vector3 a = ToRaylibCoords(f.p0, opts);
            Vector3 b = ToRaylibCoords(f.p1, opts);
            Vector3 d = ToRaylibCoords(f.p2, opts);
            for (const Vector3 &pt : {a, b, d})
            {
                c.bounds.min.x = std::min(c.bounds.min.x, pt.x);
                c.bounds.min.y = std::min(c.bounds.min.y, pt.y);
                c.bounds.min.z = std::min(c.bounds.min.z, pt.z);
                c.bounds.max.x = std::max(c.bounds.max.x, pt.x);
                c.bounds.max.y = std::max(c.bounds.max.y, pt.y);
                c.bounds.max.z = std::max(c.bounds.max.z, pt.z);
            }
        }
        return c;
    }

    static Vector3 ParseOriginString(const std::string &value)
    {
        std::istringstream iss(value);
        Vector3 v = {0, 0, 0};
        iss >> v.x >> v.y >> v.z;
        return v;
    }

    static bool TryParseFloat(const std::string &s, float &out)
    {
        if (s.empty())
            return false;
        char *end = nullptr;
        const float v = std::strtof(s.c_str(), &end);
        if (end == s.c_str() || *end != '\0')
            return false;
        out = v;
        return true;
    }

} // namespace

std::string MapEntity::GetProperty(const std::string &key, const std::string &fallback) const
{
    for (const auto &[k, v] : properties)
    {
        if (k == key)
            return v;
    }
    return fallback;
}

Vector3 MapEntity::GetVector3(const std::string &key, Vector3 fallback) const
{
    std::string val = GetProperty(key, "");
    if (val.empty())
        return fallback;
    return ParseOriginString(val);
}

LoadedMap LoadQuakeMap(const std::string &filePath, const MapLoadOptions &options)
{
    LoadedMap result;

    std::ifstream file(filePath, std::ios::in | std::ios::binary);
    if (!file.is_open())
    {
        TraceLog(LOG_ERROR, "MAP: Failed to open file %s", filePath.c_str());
        return result;
    }

    std::ostringstream ss;
    ss << file.rdbuf();
    std::vector<std::string> tokens = TokenizeMap(ss.str());

    size_t idx = 0;
    auto peek = [&]() -> std::string
    { return idx < tokens.size() ? tokens[idx] : ""; };
    auto consume = [&]() -> std::string
    { return idx < tokens.size() ? tokens[idx++] : ""; };

    while (idx < tokens.size())
    {
        if (consume() != "{")
            continue;

        MapEntity entity;
        while (idx < tokens.size())
        {
            std::string t = peek();
            if (t == "}")
            {
                consume();
                break;
            }
            if (t == "{")
            {
                // Brush
                consume(); // '{'
                MapBrush brush;

                while (idx < tokens.size() && peek() != "}")
                {
                    auto parsePoint = [&](bool &ok) -> Vector3
                    {
                        ok = false;
                        if (peek() == "(")
                            consume();
                        float x = 0.0f, y = 0.0f, z = 0.0f;
                        if (!TryParseFloat(consume(), x) ||
                            !TryParseFloat(consume(), y) ||
                            !TryParseFloat(consume(), z))
                        {
                            return {0.0f, 0.0f, 0.0f};
                        }
                        if (peek() == ")")
                            consume();
                        ok = true;
                        return {x, y, z};
                    };

                    bool ok0 = false, ok1 = false, ok2 = false;
                    MapBrushFace face;
                    face.p0 = parsePoint(ok0);
                    face.p1 = parsePoint(ok1);
                    face.p2 = parsePoint(ok2);
                    if (!ok0 || !ok1 || !ok2)
                    {
                        while (idx < tokens.size() && peek() != "(" && peek() != "}")
                            consume();
                        continue;
                    }

                    face.texture = consume();

                    // Пропускаем [ ... ] блоки (Valve 220 UV-оси)
                    if (peek() == "[")
                    {
                        int depth = 0;
                        while (idx < tokens.size() && peek() != "(" && peek() != "}")
                        {
                            const std::string tok = consume();
                            if (tok == "[")
                                ++depth;
                            else if (tok == "]")
                                --depth;
                        }
                        // После первого [ ... ] может идти второй [ ... ]
                        if (peek() == "[")
                        {
                            depth = 0;
                            while (idx < tokens.size() && peek() != "(" && peek() != "}")
                            {
                                const std::string tok = consume();
                                if (tok == "[")
                                    ++depth;
                                else if (tok == "]")
                                    --depth;
                            }
                        }
                        // Далее rotation, scaleX, scaleY — парсим как числа
                        float tmp = 0.0f;
                        if (TryParseFloat(peek(), tmp))
                        {
                            consume();
                            face.rotation = tmp;
                        }
                        if (TryParseFloat(peek(), tmp))
                        {
                            consume();
                            face.scaleX = tmp;
                        }
                        if (TryParseFloat(peek(), tmp))
                        {
                            consume();
                            face.scaleY = tmp;
                        }
                        brush.faces.push_back(face);
                        continue;
                    }

                    // Старый формат: offsetX offsetY rotation scaleX scaleY
                    float tmp = 0.0f;
                    if (TryParseFloat(peek(), tmp))
                    {
                        consume();
                        face.offsetX = tmp;
                    }
                    if (TryParseFloat(peek(), tmp))
                    {
                        consume();
                        face.offsetY = tmp;
                    }
                    if (TryParseFloat(peek(), tmp))
                    {
                        consume();
                        face.rotation = tmp;
                    }
                    if (TryParseFloat(peek(), tmp))
                    {
                        consume();
                        face.scaleX = tmp;
                    }
                    if (TryParseFloat(peek(), tmp))
                    {
                        consume();
                        face.scaleY = tmp;
                    }

                    while (idx < tokens.size() && peek() != "(" && peek() != "}")
                    {
                        if (!TryParseFloat(peek(), tmp))
                            break;
                        consume();
                    }

                    brush.faces.push_back(face);
                }

                if (peek() == "}")
                    consume();
                entity.brushes.push_back(std::move(brush));
            }
            else
            {
                // Key / Value
                std::string key = consume();
                std::string val = (idx < tokens.size() && peek() != "}") ? consume() : "";
                if (key == "classname")
                    entity.classname = val;
                entity.properties.emplace_back(std::move(key), std::move(val));
            }
        }

        for (const auto &brush : entity.brushes)
        {
            result.brushColliders.push_back(BuildBrushCollider(brush, options));

            Model bm = BuildBrushModel(brush, options);
            if (bm.meshCount > 0)
            {
                result.brushModels.push_back(bm);
                result.brushModelTextures.push_back(PickBrushTexture(brush));
            }
        }

        if (entity.classname == "info_player_start")
        {
            Vector3 origin = entity.GetVector3("origin");
            result.spawnPoints.push_back(ToRaylibCoords(origin, options));
        }
        else if (entity.classname == "light")
        {
            Vector3 origin = ToRaylibCoords(entity.GetVector3("origin"), options);
            result.lightPositions.push_back(origin);

            MapLight light{};
            light.position = origin;
            light.color = ParseColorString(entity.GetProperty("_color", ""));

            float intensity = 300.0f;
            if (TryParseFloat(entity.GetProperty("light", ""), intensity) && intensity > 0.0f)
                light.intensity = intensity;

            result.lights.push_back(light);
        }

        result.entities.push_back(std::move(entity));
    }

    TraceLog(LOG_INFO, "MAP: loaded %zu brushes, %zu lights, %zu spawns from %s",
             result.brushModels.size(), result.lights.size(), result.spawnPoints.size(), filePath.c_str());

    return result;
}

void UnloadQuakeMap(LoadedMap &map)
{
    for (Model &m : map.brushModels)
    {
        UnloadModel(m);
    }
    map.brushModels.clear();
    map.brushModelTextures.clear();
    map.entities.clear();
    map.spawnPoints.clear();
    map.lightPositions.clear();
    map.lights.clear();
    map.brushColliders.clear();
}