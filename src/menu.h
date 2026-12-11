#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <SDL.h>

// actions the menu asks the frontend to carry out
enum { MA_NONE, MA_SAVE, MA_LOAD, MA_RESET, MA_QUIT, MA_CLOSED, MA_LAUNCHER, MA_RESTART_APP,
       MA_VIEW_BOX, MA_VIEW_CART, MA_VIEW_MANUAL };
// where the menu was opened from: in a game, or on the game selection screen
enum { MENU_GAME, MENU_LAUNCHER };

#define MENU_W 480  // overlay canvas size
#define MENU_H 270

bool menu_is_open(void);
// Extras: the game whose box / cartridge / manual the View items show (0..2)
void menu_set_extras_game(int game);
int menu_extras_game(void);
void menu_open_launcher_extras(void);  // the game selection screen's Extras: all three games
void menu_open_extras(void);           // back from a viewer: the Extras page it was opened from
void menu_open(int context);
void menu_close(void);
void menu_set_game_title(const char* title);  // heading of the in-game menu
void menu_handle_event(const SDL_Event* e);
// mouse in canvas coordinates: move, left click, right click (back), wheel
enum { MOUSE_MOVE, MOUSE_LEFT, MOUSE_RIGHT, MOUSE_WHEEL_UP, MOUSE_WHEEL_DOWN };
void menu_mouse(int x, int y, int what);
int menu_take_action(void);
void menu_toast(const char* fmt, ...);
void menu_set_status(const char* text);   // small status line (fps / coverage), NULL to hide
// returns the RGBA overlay canvas (MENU_W x MENU_H), or NULL when there is nothing to draw
const uint32_t* menu_render(int* w, int* h);
// true for the keys that open / close the menu: F2 and Esc
bool menu_is_menu_key(SDL_Scancode sc);
// a setting marked [RESTART] changed since the game was last (re)started
bool menu_restart_pending(void);
// the 3D viewer's text: title, a hint, the Controls button and its table, in the pixel font.
// The canvas has the window's shape (MENU_H high); btn receives the button's canvas rect x, y, w, h.
typedef struct ViewerHud {
  const char* title;
  const char* sub;
  const char* hint;
  const char* rows[12][4];
  int nrows;
  bool loading, ctlOpen, hover;
} ViewerHud;
const uint32_t* menu_render_viewer_hud(int winW, int winH, const ViewerHud* v, int* w, int* h, int btn[4]);
void menu_restart_done(void);
