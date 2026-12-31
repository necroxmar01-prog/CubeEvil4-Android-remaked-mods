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
extern "C" void re4_title_menu_seen(void);  // the options or the card screen show: the few touch buttons, as in the menu

// options_menu.cpp
extern "C" const titlescene::Options* re4_options(float t);  // what to draw at `t` seconds, 0: none
extern "C" unsigned re4_option_words(unsigned char* to, int* w, int* h);  // as re4_title_words
extern "C" int re4_options_shown(void);     // 1 opened from the title, 2 over the paused game, 0: none, or the game's own
extern "C" float re4_options_in(void);      // how far the dark behind them has come (0..1)
extern "C" void re4_options_refused(void);  // no place for the pictures: the game's own options
extern "C" void re4_options_try(int screen, int ask);  // the runtime test's

extern "C" const titlescene::CardList* re4_card_saved(float t);  // card_list.cpp: the saved games, 0: none
extern "C" unsigned re4_card_words(unsigned char* to, int* w, int* h);  // card_list.cpp
extern "C" int re4_card_list_test(int draw);
extern "C" const titlescene::Cross* re4_cross(void);  // shortcuts.cpp
extern "C" void re4_cross_words(const titlescene::Box* box, float wide, float high, bool rtl);
extern "C" int re4_shortcut_icons(unsigned char* to);
extern "C" const titlescene::Hud* re4_hud_ring(void);  // hud_ring.cpp
extern "C" unsigned re4_hud_ring_picture(unsigned char* to, int* wide, int* high);
extern "C" int re4_hud_ring_unit(int classNo);
extern "C" void re4_shortcut_try(int assign);

// The file with a menu's words in the app's languages (port/tools/title_words.py), the place of the app's one; 0 without
const unsigned char* re4_words_language(const unsigned char* p, unsigned size, int words);
// the words' picture into `to` (0: only its size), their places into `box`; the bytes, 0 when the file is not whole
unsigned re4_words_open(const unsigned char* language, int words, unsigned char* to, int* w, int* h, titlescene::Box* box, bool* rtl);

#endif
