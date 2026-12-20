#include <vector>
#include <iostream>
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <raylib.h>
#include "menu.h"

namespace fs = std::filesystem;

namespace
{
    int selectedButton = 0;
    Texture2D menu_image_tex{};
    std::vector<Texture2D> buttons_menu;
    Texture2D menu_info_tex{};
    Sound open_menu_buttons{};
    Music bgm{};
    bool bgmLoaded = false;
    float fontSize = 24.0f;
    float spacing = 2.0f;
    Font menuFont{};
    float gVolumeScale = 1.0f;
    std::vector<std::string> complexityLevels;
    int selectedComplexity = 0;
    int chosenComplexity = -1; // пригодится при старте игры
    std::string loadedModConfigPath;
}

static std::string trimLine(const std::string &s)
{
    const size_t first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return {};
    const size_t last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}

static void loadComplexityFromModConfig(const fs::path &modPath)
{
    complexityLevels.clear();
    selectedComplexity = 0;

    const fs::path cfgPath = modPath / "mod.cfg";
    loadedModConfigPath = cfgPath.string();

    std::ifstream in(cfgPath);
    if (!in.is_open())
    {
        complexityLevels = {"EASY", "NORMAL", "HARD"};
        return;
    }

    bool inComBlock = false;
    std::string line;
    while (std::getline(in, line))
    {
        std::string trimmed = trimLine(line);
        if (trimmed.empty() || trimmed[0] == '#')
            continue;

        if (!inComBlock)
        {
            // Поддерживаем "com{", "com {", и отдельный "com" на строке
            if (trimmed == "com{" || trimmed == "com {" || trimmed == "com")
            {
                if (trimmed == "com")
                {
                    std::string nextLine;
                    while (std::getline(in, nextLine))
                    {
                        std::string t2 = trimLine(nextLine);
                        if (t2.empty() || t2[0] == '#')
                            continue;
                        if (t2 == "{")
                            inComBlock = true;
                        break;
                    }
                }
                else
                {
                    inComBlock = true;
                }
            }
            continue;
        }

        if (trimmed == "}")
        {
            inComBlock = false;
            break; // если после com{ ... } появятся другие секции, уберите break
        }

        complexityLevels.push_back(trimmed);
    }

    if (complexityLevels.empty())
        complexityLevels = {"EASY", "NORMAL", "HARD"};
}

static float clampVolumeScale(int volume)
{
    return static_cast<float>(std::clamp(volume, 0, 100)) / 100.0f;
}

static void applyAudioVolumes(int volume)
{
    gVolumeScale = clampVolumeScale(volume);
    if (open_menu_buttons.frameCount > 0)
        SetSoundVolume(open_menu_buttons, 0.7f * gVolumeScale);
    if (bgmLoaded)
        SetMusicVolume(bgm, 0.35f * gVolumeScale);
}

int init(const std::string &mod, settings &sett)
{
    fs::path modPath(mod);

    if (menu_image_tex.id != 0)
    {
        UnloadTexture(menu_image_tex);
        menu_image_tex = {};
    }
    if (menu_info_tex.id != 0)
    {
        UnloadTexture(menu_info_tex);
        menu_info_tex = {};
    }
    for (Texture2D &t : buttons_menu)
    {
        if (t.id != 0)
            UnloadTexture(t);
    }
    buttons_menu.clear();
    if (open_menu_buttons.frameCount > 0)
    {
        UnloadSound(open_menu_buttons);
        open_menu_buttons = {};
    }
    if (bgmLoaded)
    {
        UnloadMusicStream(bgm);
        bgm = {};
        bgmLoaded = false;
    }
    if (menuFont.texture.id != 0)
    {
        UnloadFont(menuFont);
        menuFont = {};
    }

    fs::path bgPath = modPath / "background_menu.png";
    if (fs::exists(bgPath))
    {
        Image img = LoadImage(bgPath.string().c_str());
        if (img.data != nullptr)
        {
            menu_image_tex = LoadTextureFromImage(img);
            UnloadImage(img);
        }
    }

    fs::path infoPath = modPath / "info.png";
    if (fs::exists(infoPath))
    {
        Image img = LoadImage(infoPath.string().c_str());
        if (img.data != nullptr)
        {
            menu_info_tex = LoadTextureFromImage(img);
            UnloadImage(img);
        }
    }

    for (int i = 0; i < 5; i++)
    {
        fs::path buttonPath = modPath / ("button" + std::to_string(i) + ".png");
        if (!fs::exists(buttonPath))
        {
            std::cerr << "Missing button texture: " << buttonPath << "\n";
            continue;
        }
        Image btnImg = LoadImage(buttonPath.string().c_str());
        if (btnImg.data != nullptr)
        {
            buttons_menu.push_back(LoadTextureFromImage(btnImg));
            UnloadImage(btnImg);
        }
    }

    fs::path soundPath = modPath / "open_menu_buttons.mp3";
    if (fs::exists(soundPath))
        open_menu_buttons = LoadSound(soundPath.string().c_str());

    fs::path musicPath = modPath / "menu_music.mp3";
    if (fs::exists(musicPath))
    {
        bgm = LoadMusicStream(musicPath.string().c_str());
        bgmLoaded = (bgm.stream.buffer != nullptr);
    }

    fs::path fontPath = modPath / "font.ttf";
    if (fs::exists(fontPath))
    {
        int codepointsCount = 0;
        int *codepoints = LoadCodepoints(
            " !\"#$%&'()*+,-./0123456789:;<=>?@"
            "ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_`"
            "abcdefghijklmnopqrstuvwxyz{|}~",
            &codepointsCount);

        menuFont = LoadFontEx(fontPath.string().c_str(), 48, codepoints, codepointsCount);
        UnloadCodepoints(codepoints);
        SetTextureFilter(menuFont.texture, TEXTURE_FILTER_POINT);
    }

    fs::path settingsPath = "./settings.txt";
    sett = {60, 100, 1.0f, false};
    if (fs::exists(settingsPath))
    {
        std::ifstream stt(settingsPath);
        std::string tmp;
        if (stt >> tmp)
            sett.max_fps = std::atoi(tmp.c_str());
        if (stt >> tmp)
            sett.volume = std::atoi(tmp.c_str());
        if (stt >> tmp)
            sett.mouse_sensivity = static_cast<float>(std::atof(tmp.c_str()));
        if (stt >> tmp)
            sett.show_fps = (tmp == "true" || tmp == "1");

        sett.volume = std::clamp(sett.volume, 0, 100);
        sett.mouse_sensivity = std::clamp(sett.mouse_sensivity, 0.05f, 10.0f);
        if (sett.max_fps > 0)
            SetTargetFPS(sett.max_fps);
    }
    else
    {
        std::cout << "this is first run\n";
        std::ofstream stt(settingsPath);
        stt << "60 100 1.0 false\n";
    }

    const float winH = static_cast<float>(GetScreenHeight());
    fontSize = winH * 0.055f;
    spacing = fontSize * 0.08f;

    applyAudioVolumes(sett.volume);

    loadComplexityFromModConfig(modPath);
    std::cout << "Mod cfg: " << loadedModConfigPath
              << " | levels: " << complexityLevels.size() << "\n";
    return 0;
}

int menu_ready()
{
    EnableCursor();
    HideCursor();
    if (bgmLoaded && !IsMusicStreamPlaying(bgm))
    {
        SetMusicVolume(bgm, 0.35f * gVolumeScale);
        PlayMusicStream(bgm);
    }
    return 0;
}

static void drawFullscreenTex(const Texture2D &tex, float winW, float winH)
{
    if (tex.id == 0)
        return;
    Rectangle src{0.0f, 0.0f, static_cast<float>(tex.width), static_cast<float>(tex.height)};
    Rectangle dst{0.0f, 0.0f, winW, winH};
    DrawTexturePro(tex, src, dst, {0.0f, 0.0f}, 0.0f, WHITE);
}

int menu(STATUS &status, bool &isButtonsMenu, int width, int height,
         Texture2D &cursorTex, bool &running, settings &sett)
{
    if (bgmLoaded)
        UpdateMusicStream(bgm);

    const float winW = static_cast<float>(GetScreenWidth());
    const float winH = static_cast<float>(GetScreenHeight());
    const Font &activeFont = (menuFont.texture.id != 0) ? menuFont : GetFontDefault();

    if (status != STATUS_MENU)
    {
        if (status == INFO)
            drawFullscreenTex(menu_info_tex, winW, winH);
        else
            drawFullscreenTex(menu_image_tex, winW, winH);

        DrawRectangle(0, 0, static_cast<int>(winW), static_cast<int>(winH), Color{0, 0, 0, 140});

        const char *title =
            (status == SETTINGS) ? "SETTINGS (ESC - BACK)" : (status == COMPLEXITY) ? "COMPLEXITY (ESC - BACK)"
                                                         : (status == LOAD)         ? "LOAD GAME (ESC - BACK)"
                                                         : (status == SAVE)         ? "SAVE GAME (ESC - BACK)"
                                                                                    : "INFO (ESC - BACK)";

        DrawTextEx(activeFont, title, Vector2{winW * 0.14f, winH * 0.25f}, fontSize, spacing, RED);

        if (status == SETTINGS)
        {
            static int selectedSetting = 0;

            if (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_A) || IsKeyPressed(KEY_D))
                selectedSetting = (selectedSetting % 2 == 0) ? (selectedSetting + 1) : (selectedSetting - 1);
            if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_W) || IsKeyPressed(KEY_S))
                selectedSetting = (selectedSetting + 2) % 4;

            const bool dec = IsKeyPressed(KEY_Q) || IsKeyPressed(KEY_MINUS) || IsKeyPressed(KEY_KP_SUBTRACT);
            const bool inc = IsKeyPressed(KEY_E) || IsKeyPressed(KEY_EQUAL) || IsKeyPressed(KEY_KP_ADD);
            const bool toggle = IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE);

            static constexpr int fpsPresets[] = {30, 60, 120, 144, 240, 0};
            static constexpr int fpsCount = sizeof(fpsPresets) / sizeof(fpsPresets[0]);

            if (dec || inc || toggle)
            {
                switch (selectedSetting)
                {
                case 0:
                {
                    int idx = 1;
                    for (int k = 0; k < fpsCount; k++)
                    {
                        if (fpsPresets[k] == sett.max_fps)
                        {
                            idx = k;
                            break;
                        }
                    }
                    if (inc || toggle)
                        idx = (idx + 1) % fpsCount;
                    else if (dec)
                        idx = (idx - 1 + fpsCount) % fpsCount;
                    sett.max_fps = fpsPresets[idx];
                    SetTargetFPS(sett.max_fps);
                    break;
                }
                case 1:
                    if (inc)
                        sett.volume = std::min(100, sett.volume + 5);
                    if (dec)
                        sett.volume = std::max(0, sett.volume - 5);
                    if (toggle)
                        sett.volume = (sett.volume == 0) ? 100 : 0;
                    applyAudioVolumes(sett.volume);
                    break;
                case 2:
                    if (inc)
                        sett.mouse_sensivity = std::min(5.0f, sett.mouse_sensivity + 0.1f);
                    if (dec)
                        sett.mouse_sensivity = std::max(0.1f, sett.mouse_sensivity - 0.1f);
                    if (toggle)
                        sett.mouse_sensivity = 1.0f;
                    break;
                case 3:
                    sett.show_fps = !sett.show_fps;
                    break;
                }
            }

            struct SettingRow
            {
                const char *label;
                std::string value;
                float xRatio;
                float yRatio;
                bool alignRight;
            };

            const SettingRow rows[4] = {
                {"max FPS: ", (sett.max_fps == 0) ? "UNLIMITED" : std::to_string(sett.max_fps), 0.17f, 0.34f, false},
                {"volume: ", std::to_string(sett.volume) + "%", 0.83f, 0.34f, true},
                {"sensivity: ", TextFormat("%.2f", sett.mouse_sensivity), 0.17f, 0.66f, false},
                {"show FPS: ", sett.show_fps ? "ON" : "OFF", 0.83f, 0.66f, true},
            };

            for (int i = 0; i < 4; i++)
            {
                const Color col = (i == selectedSetting) ? Color{255, 0, 0, 255} : Color{175, 0, 0, 255};
                const std::string line = std::string(rows[i].label) + rows[i].value;

                Vector2 pos{winW * rows[i].xRatio, winH * rows[i].yRatio};
                if (rows[i].alignRight)
                {
                    const Vector2 size = MeasureTextEx(activeFont, line.c_str(), fontSize, spacing);
                    pos.x -= size.x;
                }
                DrawTextEx(activeFont, line.c_str(), pos, fontSize, spacing, col);
            }

            DrawTextEx(
                activeFont,
                "Arrows: select | -/+ or Q/E or Enter: change | ESC: save & back",
                Vector2{winW * 0.17f, winH * 0.84f},
                fontSize * 0.65f,
                spacing * 0.65f,
                LIGHTGRAY);
        }

        if (status == COMPLEXITY)
        {
            const int count = static_cast<int>(complexityLevels.size());
            if (count > 0)
            {
                if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S))
                    selectedComplexity = (selectedComplexity + 1) % count;
                if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W))
                    selectedComplexity = (selectedComplexity - 1 + count) % count;

                const float btnX = winW * 0.17f;
                const float startY = winH * 0.36f;
                const float btnW = winW * 0.34f;
                const float btnH = winH * 0.085f;
                const float gapY = winH * 0.025f;

                const Vector2 mouse = GetMousePosition();
                int clickedIdx = -1;

                for (int i = 0; i < count; i++)
                {
                    const Rectangle rect{
                        btnX,
                        startY + static_cast<float>(i) * (btnH + gapY),
                        btnW,
                        btnH};

                    const bool hovered = CheckCollisionPointRec(mouse, rect);
                    if (hovered)
                    {
                        selectedComplexity = i;
                        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
                            clickedIdx = i;
                    }

                    const bool isSelected = (i == selectedComplexity);
                    const Color boxColor = isSelected
                                               ? Color{120, 15, 15, 220}
                                               : Color{30, 30, 38, 190};
                    const Color borderColor = isSelected
                                                  ? Color{255, 40, 40, 255}
                                                  : Color{140, 40, 40, 255};
                    const Color textColor = isSelected
                                                ? WHITE
                                                : Color{215, 215, 215, 255};

                    DrawRectangleRec(rect, boxColor);
                    DrawRectangleLinesEx(rect, isSelected ? 3.0f : 1.5f, borderColor);

                    const float labelSize = fontSize * 0.85f;
                    const Vector2 textSize = MeasureTextEx(activeFont, complexityLevels[i].c_str(), labelSize, spacing);
                    const Vector2 textPos{
                        rect.x + 20.0f,
                        rect.y + (rect.height - textSize.y) * 0.5f};

                    DrawTextEx(activeFont, complexityLevels[i].c_str(), textPos, labelSize, spacing, textColor);

                    if (isSelected && cursorTex.id != 0)
                    {
                        const Rectangle curDst{
                            rect.x - 62.0f,
                            rect.y + (rect.height - 52.0f) * 0.5f,
                            52.0f,
                            52.0f};
                        DrawTexturePro(
                            cursorTex,
                            {0.0f, 0.0f, static_cast<float>(cursorTex.width), static_cast<float>(cursorTex.height)},
                            curDst,
                            {0.0f, 0.0f},
                            0.0f,
                            WHITE);
                    }
                }

                if (clickedIdx == -1 && (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE)))
                    clickedIdx = selectedComplexity;

                if (clickedIdx != -1)
                {
                    chosenComplexity = clickedIdx;
                    if (open_menu_buttons.frameCount > 0)
                        PlaySound(open_menu_buttons);
                    status = GAME;
                    isButtonsMenu = false;
                    return 0;
                }
            }
        }

        if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_BACKSPACE))
        {
            if (status == SETTINGS)
            {
                sett.volume = std::clamp(sett.volume, 0, 100);
                sett.mouse_sensivity = std::clamp(sett.mouse_sensivity, 0.05f, 10.0f);

                std::ofstream out("./settings.txt");
                if (out.is_open())
                {
                    out << sett.max_fps << " "
                        << sett.volume << " "
                        << sett.mouse_sensivity << " "
                        << (sett.show_fps ? "true" : "false") << "\n";
                }
            }
            if (open_menu_buttons.frameCount > 0)
                PlaySound(open_menu_buttons);
            status = STATUS_MENU;
            isButtonsMenu = true;
        }
        return 0;
    }

    drawFullscreenTex(menu_image_tex, winW, winH);

    if (IsKeyPressed(KEY_ESCAPE))
    {
        isButtonsMenu = !isButtonsMenu;
        if (open_menu_buttons.frameCount > 0)
            PlaySound(open_menu_buttons);
    }

    if (!isButtonsMenu)
    {
        if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE))
        {
            isButtonsMenu = true;
            if (open_menu_buttons.frameCount > 0)
                PlaySound(open_menu_buttons);
        }
        return 0;
    }

    if (buttons_menu.empty())
        return 0;

    if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S))
        selectedButton = (selectedButton + 1) % static_cast<int>(buttons_menu.size());
    if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W))
        selectedButton = (selectedButton - 1 + static_cast<int>(buttons_menu.size())) % static_cast<int>(buttons_menu.size());

    const float marginLeft = winW * 0.14f;
    const float startY = winH * 0.28f;
    const float spacingY = winH * 0.095f;
    const float targetH = winH * 0.075f;

    Vector2 mouse = GetMousePosition();
    DrawRectangle(0, 0, width, height, Color{255, 165, 0, 50});

    int triggeredButton = -1;

    for (size_t i = 0; i < buttons_menu.size(); i++)
    {
        const Texture2D &btn = buttons_menu[i];
        if (btn.id == 0)
            continue;

        const float aspect = (btn.height > 0) ? (static_cast<float>(btn.width) / static_cast<float>(btn.height)) : 3.0f;
        const float btnW = targetH * aspect;
        const float btnH = targetH;

        const bool isSelected = (static_cast<int>(i) == selectedButton);
        const float offsetX = isSelected ? (winW * 0.025f) : 0.0f;

        Rectangle btnRect{marginLeft + offsetX, startY + static_cast<float>(i) * spacingY, btnW, btnH};

        if (CheckCollisionPointRec(mouse, btnRect))
        {
            selectedButton = static_cast<int>(i);
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
                triggeredButton = static_cast<int>(i);
        }

        Color tint = isSelected ? WHITE : Color{180, 180, 180, 255};
        DrawTexturePro(btn, {0.0f, 0.0f, static_cast<float>(btn.width), static_cast<float>(btn.height)}, btnRect, {0, 0}, 0.0f, tint);

        if (isSelected && cursorTex.id != 0)
        {
            Rectangle curDest{btnRect.x - 59.0f, btnRect.y + btnRect.height * 0.35f, 55.0f, 55.0f};
            DrawTexturePro(cursorTex, {0.0f, 0.0f, static_cast<float>(cursorTex.width), static_cast<float>(cursorTex.height)}, curDest, {0, 0}, 0.0f, WHITE);
        }
    }

    if (triggeredButton == -1 && (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE)))
        triggeredButton = selectedButton;

    if (triggeredButton != -1)
    {
        if (open_menu_buttons.frameCount > 0)
            PlaySound(open_menu_buttons);

        switch (triggeredButton)
        {
        case 0:
            status = COMPLEXITY;
            isButtonsMenu = false;
            break;
        case 1:
            status = SETTINGS;
            isButtonsMenu = false;
            break;
        case 2:
            status = LOAD;
            isButtonsMenu = false;
            break;
        case 3:
            status = INFO;
            isButtonsMenu = false;
            break;
        case 4:
            running = false;
            break;
        default:
            break;
        }
        return 0;
    }

    return 0;
}