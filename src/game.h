#pragma once

#include <string>
#include <raylib.h>
#include <menu.h>

// Если STATUS и settings уже объявлены в menu.h, подключайте menu.h до game.h
// или вынесите их в общий types.h.
struct settings;

struct GameComplexityConfig
{
    int index = 0;
    std::string label = "normal";
    float playerSpeed = 7.5f;
};

int game_init(const std::string &mod, int complexityIndex, const std::string &complexityLabel, std::string levelName);
int game_ready();
int game_update_and_draw(STATUS &status, bool &isButtonsMenu, int width, int height,
                         bool &running, const settings &sett, float sens);
void game_unload();