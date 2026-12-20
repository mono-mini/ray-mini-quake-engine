#pragma once
#include <string>

enum STATUS
{
    STATUS_MENU,
    INFO,
    SETTINGS,
    COMPLEXITY,
    LOAD,
    GAME,
    SAVE
};

struct settings
{
    int max_fps = 60;
    int volume = 100;
    float mouse_sensivity = 1.0;
    bool show_fps = false;
};

int init(const std::string &mod, settings &sett);
int menu_ready();
int menu(STATUS &status, bool &isButtonsMenu, int width, int height,
         Texture2D &cursorTex, bool &running, settings &sett);