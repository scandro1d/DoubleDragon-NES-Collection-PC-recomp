// Game selection screen: the three games' box art with their titles underneath (click either, or
// pick with the keyboard / a gamepad), and the Settings and Quit buttons below them.
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <SDL.h>

#define LAUNCHER_W 1440  // canvas size (3x the settings menu canvas, which is drawn on top)
#define LAUNCHER_H 810

enum { LCH_NONE = -1, LCH_SETTINGS = 100, LCH_QUIT = 101, LCH_EXTRAS = 102 };  // 0..2 = start that game

void launcher_init(const char* baseDir);       // loads the box art next to the exe
void launcher_set_available(int game, const char* problem);  // NULL = playable, else why not
void launcher_select(int game);
int launcher_selected(void);
void launcher_handle_event(const SDL_Event* e);
void launcher_mouse(int x, int y, int what);  // canvas coordinates, what = MOUSE_* (menu.h)
int launcher_take_choice(void);
// the screen, with the settings menu / toasts (menuCanvas, MENU_W x MENU_H) drawn on top
const uint32_t* launcher_render(const uint32_t* menuCanvas, int* w, int* h);
