#include <raylib.h>
#include <raymath.h>
#include <raylib_camera_utils.hpp>
#include "menu.h"
#include "game.h"
#include <filesystem>
#include <vector>
#include <iostream>
#include <fstream>

namespace fs = std::filesystem;

settings sett;

constexpr float baseSens = 0.0025f;
const float sens = baseSens * sett.mouse_sensivity;

int main(int argc, char *argv[])
{
    std::string mod = "./base";
    bool isMenu = true;
    bool isButtonsMenu = false;
    bool prevIsMenu = false;
    int selectedButton = 0;
    Font menuFont = {};
    if (argc > 1)
    {
        if (std::string(argv[1]) == "-game")
        {
            if (argc > 2 && std::filesystem::exists(argv[2]))
            {
                mod = argv[2];
            }
            else
            {
                std::cerr << "Path does not exist\n";
            }
        }
    }

    int width = 900, height = 600;

    SetConfigFlags(FLAG_WINDOW_RESIZABLE);
    InitWindow(width, height, "xeka");
    SetExitKey(KEY_NULL);
    InitAudioDevice();
    SetWindowMinSize(320, 240);

    Image menu_cursor_image = LoadImage(std::string(mod + "/cursor_menu.png").c_str());
    Texture2D menu_cursor_image_tex = LoadTextureFromImage(menu_cursor_image);
    UnloadImage(menu_cursor_image);

    init(mod, sett);

    if (sett.max_fps != 0)
        SetTargetFPS(sett.max_fps);

    int monitor = GetCurrentMonitor();
    int monW = GetMonitorWidth(monitor);
    int monH = GetMonitorHeight(monitor);

    SetWindowSize((int)monW, (int)monH);

    ToggleBorderlessWindowed();

    STATUS status = STATUS_MENU;
    STATUS prevStatus = GAME; // чтобы на первом кадре сработал menu_ready()
    bool running = true;

    while (!WindowShouldClose() && running)
    {
        const float dt = GetFrameTime();

        if (status != prevStatus)
        {
            if (status == GAME)
            {
                game_init(mod, 0, "normal", "test.map"); // замените на имя вашего .map файла
                game_ready();
            }
            else
            {
                if (prevStatus == GAME)
                    game_unload();
                menu_ready();
            }

            prevStatus = status;
        }

        if (IsKeyPressed(KEY_F11))
        {
            ToggleBorderlessWindowed();
        }
        if (IsWindowResized())
        {
            width = GetScreenWidth();
            height = GetScreenHeight();
        }

        BeginDrawing();
        ClearBackground(Color{20, 22, 29, 255});

        if (status == GAME)
        {
            if (IsKeyPressed(KEY_ESCAPE))
            {
                status = STATUS_MENU;
                isButtonsMenu = false;
            }
            else
            {
                game_update_and_draw(status, isButtonsMenu, monW, monH, running, sett, sens);
            }
        }

        if (status == STATUS_MENU || status == INFO || status == SETTINGS || status == COMPLEXITY || status == LOAD)
        {
            menu(status, isButtonsMenu, width, height, menu_cursor_image_tex, running, sett);

            if (menu_cursor_image_tex.id != 0)
            {
                Vector2 mouse = GetMousePosition();
                const float scale = 2.0f;
                Vector2 hotspot = {0.0f, 0.0f};

                Rectangle src = {0.0f, 0.0f, (float)menu_cursor_image_tex.width, (float)menu_cursor_image_tex.height};
                Rectangle dst = {
                    mouse.x - hotspot.x * scale,
                    mouse.y - hotspot.y * scale,
                    55.0f,
                    55.0f};

                DrawTexturePro(menu_cursor_image_tex, src, dst, {0.0f, 0.0f}, 0.0f, WHITE);
            }
        }

        if (sett.show_fps)
            DrawFPS(1, 1);

        EndDrawing();
    }

    std::ofstream out("./settings.txt");
    if (out.is_open())
    {
        out << sett.max_fps << " "
            << sett.volume << " "
            << sett.mouse_sensivity << " "
            << (sett.show_fps ? "true" : "false") << "\n";
    }

    EnableCursor();
    ShowCursor();
    CloseAudioDevice();
    CloseWindow();
    return 0;
}
