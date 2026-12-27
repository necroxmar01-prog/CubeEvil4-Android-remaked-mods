// The title's own menu (runtime/title_menu.cpp) for the scene that draws it (runtime/title_scene.cpp)
#ifndef RE4_TITLE_MENU_H
#define RE4_TITLE_MENU_H

#include "title_scene_draw.h"

// title_scene.cpp
extern "C" int re4_title_own_menu(void);           // the scene and our lettering show: the menu can be ours
extern "C" void re4_title_view(float* left, float* right, float* top, float* bottom);  // what of the design the screen shows

// title_menu.cpp
extern "C" const titlescene::Menu* re4_title_menu(float t);  // what to draw at `t` seconds, 0: the game's own units
extern "C" unsigned re4_title_words(unsigned char* to, int* w, int* h);  // the language's words, I4; the bytes, 0 none

#endif
