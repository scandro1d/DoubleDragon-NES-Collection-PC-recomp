// Game selection screen. Drawn into a 1440x810 RGBA canvas (the settings menu canvas, 480x270,
// goes on top at 3x), so the art and text stay sharp on any window size.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include "launcher.h"
#include "image.h"
#include "games.h"
#include "menu.h"
#include "font5x7.h"

#define CW LAUNCHER_W
#define CH LAUNCHER_H
static uint32_t s_canvas[CW * CH];

// layout
#define ART_W 270
#define ART_H 405
#define ART_GAP 70
#define ART_Y 150
#define ART_X0 ((CW - (GAME_COUNT * ART_W + (GAME_COUNT - 1) * ART_GAP)) / 2)
#define TITLE_Y (ART_Y + ART_H + 18)
#define TITLE_H 62
#define BTN_Y 668
#define BTN_H 56
#define BTN_SET_X 430
#define BTN_SET_W 330
#define BTN_QUIT_X 800
#define BTN_QUIT_W 210

// the titles under the art (two lines: name, subtitle)
// (the release year ends the full title, on the smaller line: the big one has no room for it)
static const char* const kLine1[GAME_COUNT] = {"Double Dragon", "Double Dragon II", "Double Dragon III"};
static const char* const kLine2[GAME_COUNT] = {"(1988)", "The Revenge (1990)", "The Sacred Stones (1991)"};

static uint32_t* s_art[GAME_COUNT];  // ART_W x ART_H, NULL if missing
static const char* s_problem[GAME_COUNT];
static int s_focus;                  // 0..3 games, 4 settings, 5 quit
static int s_lastGameFocus;
static int s_choice = LCH_NONE;
static int s_axisX, s_axisY;          // left stick, for edge-triggered navigation
enum { F_SETTINGS = GAME_COUNT, F_QUIT = GAME_COUNT + 1 };

static inline uint32_t rgba(int r, int g, int b, int a) { return (uint32_t)(r | (g << 8) | (b << 16) | (a << 24)); }

static void fill(int x, int y, int w, int h, uint32_t c) {
  for (int j = y < 0 ? 0 : y; j < y + h && j < CH; j++)
    for (int i = x < 0 ? 0 : x; i < x + w && i < CW; i++) s_canvas[j * CW + i] = c;
}

static void blend_px(uint32_t* d, uint32_t s) {
  int a = s >> 24;
  if (a == 255) { *d = s; return; }
  if (!a) return;
  uint32_t o = *d;
  int r = ((s & 255) * a + (o & 255) * (255 - a)) / 255;
  int g = (((s >> 8) & 255) * a + ((o >> 8) & 255) * (255 - a)) / 255;
  int b = (((s >> 16) & 255) * a + ((o >> 16) & 255) * (255 - a)) / 255;
  *d = rgba(r, g, b, 255);
}

static void fill_a(int x, int y, int w, int h, uint32_t c) {
  for (int j = y < 0 ? 0 : y; j < y + h && j < CH; j++)
    for (int i = x < 0 ? 0 : x; i < x + w && i < CW; i++) blend_px(&s_canvas[j * CW + i], c);
}

static void frame_rect(int x, int y, int w, int h, int t, uint32_t c) {
  fill_a(x, y, w, t, c);
  fill_a(x, y + h - t, w, t, c);
  fill_a(x, y + t, t, h - 2 * t, c);
  fill_a(x + w - t, y + t, t, h - 2 * t, c);
}

static int text_w(const char* s, int sc) { int n = (int)strlen(s); return n ? (n * 6 - 1) * sc : 0; }

static void text(int x, int y, int sc, uint32_t c, const char* s) {
  for (int pass = 0; pass < 2; pass++) {
    int cx = x + (pass ? 0 : sc), cy = y + (pass ? 0 : sc);
    uint32_t col = pass ? c : rgba(0, 0, 0, 200);
    for (const char* p = s; *p; p++, cx += 6 * sc) {
      int ch = toupper((unsigned char)*p);
      if (ch < 32 || ch > 95) ch = '?';
      const uint8_t* gl = kFont[ch - 32];
      for (int r = 0; r < 7; r++)
        for (int b = 0; b < 5; b++)
          if (gl[r] & (16 >> b)) fill_a(cx + b * sc, cy + r * sc, sc, sc, col);
    }
  }
}
static void text_c(int cx, int y, int sc, uint32_t c, const char* s) { text(cx - text_w(s, sc) / 2, y, sc, c, s); }

void launcher_init(const char* baseDir) {
  for (int i = 0; i < GAME_COUNT; i++) {
    char p[1200];
    snprintf(p, sizeof(p), "%s%s", baseDir, g_games[i].artFile);
    uint32_t* px;
    int w, h;
    if (!image_load(p, &px, &w, &h)) continue;
    // fit into the card keeping the aspect ratio (the box art is 2:3, like the card)
    int dw = ART_W, dh = ART_W * h / w;
    if (dh > ART_H) { dh = ART_H; dw = ART_H * w / h; }
    uint32_t* scaled = malloc((size_t)dw * dh * 4);
    s_art[i] = calloc((size_t)ART_W * ART_H, 4);
    if (scaled && s_art[i]) {
      image_resize(px, w, h, scaled, dw, dh);
      int ox = (ART_W - dw) / 2, oy = (ART_H - dh) / 2;
      for (int y = 0; y < dh; y++)
        for (int x = 0; x < dw; x++) s_art[i][(oy + y) * ART_W + ox + x] = scaled[y * dw + x] | 0xff000000u;
    }
    free(scaled);
    free(px);
  }
}

void launcher_set_available(int game, const char* problem) { s_problem[game] = problem; }
void launcher_select(int game) { if (game >= 0 && game < GAME_COUNT) s_focus = s_lastGameFocus = game; }
int launcher_selected(void) { return s_lastGameFocus; }
int launcher_take_choice(void) { int c = s_choice; s_choice = LCH_NONE; return c; }

static void activate(void) {
  if (s_focus < GAME_COUNT) {
    if (s_problem[s_focus]) { menu_toast("%s", s_problem[s_focus]); return; }
    s_choice = s_focus;
  } else {
    s_choice = s_focus == F_SETTINGS ? LCH_SETTINGS : LCH_QUIT;
  }
}

static void move(int dx, int dy) {
  if (dy > 0 && s_focus < GAME_COUNT) { s_lastGameFocus = s_focus; s_focus = F_SETTINGS; return; }
  if (dy < 0 && s_focus >= GAME_COUNT) { s_focus = s_lastGameFocus; return; }
  if (dx && s_focus < GAME_COUNT) { s_focus = (s_focus + dx + GAME_COUNT) % GAME_COUNT; s_lastGameFocus = s_focus; }
  else if (dx) s_focus = s_focus == F_SETTINGS ? F_QUIT : F_SETTINGS;
}

void launcher_handle_event(const SDL_Event* e) {
  if (e->type == SDL_KEYDOWN) {
    switch (e->key.keysym.scancode) {
      case SDL_SCANCODE_LEFT: move(-1, 0); break;
      case SDL_SCANCODE_RIGHT: move(1, 0); break;
      case SDL_SCANCODE_UP: move(0, -1); break;
      case SDL_SCANCODE_DOWN: move(0, 1); break;
      case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: case SDL_SCANCODE_SPACE:
        if (!e->key.repeat) activate();
        break;
      default: break;
    }
  } else if (e->type == SDL_CONTROLLERBUTTONDOWN) {
    switch (e->cbutton.button) {
      case SDL_CONTROLLER_BUTTON_DPAD_LEFT: move(-1, 0); break;
      case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: move(1, 0); break;
      case SDL_CONTROLLER_BUTTON_DPAD_UP: move(0, -1); break;
      case SDL_CONTROLLER_BUTTON_DPAD_DOWN: move(0, 1); break;
      case SDL_CONTROLLER_BUTTON_A: case SDL_CONTROLLER_BUTTON_START: activate(); break;
      case SDL_CONTROLLER_BUTTON_BACK: s_choice = LCH_SETTINGS; break;
      default: break;
    }
  } else if (e->type == SDL_CONTROLLERAXISMOTION) {
    int v = e->caxis.value, d = v < -20000 ? -1 : v > 20000 ? 1 : 0;
    if (e->caxis.axis == SDL_CONTROLLER_AXIS_LEFTX) { if (d && d != s_axisX) move(d, 0); s_axisX = d; }
    if (e->caxis.axis == SDL_CONTROLLER_AXIS_LEFTY) { if (d && d != s_axisY) move(0, d); s_axisY = d; }
  }
}

// what is under the mouse: 0..3 a game (its art or its title), F_SETTINGS, F_QUIT, -1 nothing
static int hit(int x, int y) {
  for (int i = 0; i < GAME_COUNT; i++) {
    int ax = ART_X0 + i * (ART_W + ART_GAP);
    if (x >= ax - ART_GAP / 2 && x < ax + ART_W + ART_GAP / 2 && y >= ART_Y && y < TITLE_Y + TITLE_H) return i;
  }
  if (y >= BTN_Y && y < BTN_Y + BTN_H) {
    if (x >= BTN_SET_X && x < BTN_SET_X + BTN_SET_W) return F_SETTINGS;
    if (x >= BTN_QUIT_X && x < BTN_QUIT_X + BTN_QUIT_W) return F_QUIT;
  }
  return -1;
}

void launcher_mouse(int x, int y, int what) {
  int h = hit(x, y);
  if (what == MOUSE_MOVE) {
    if (h >= 0) { s_focus = h; if (h < GAME_COUNT) s_lastGameFocus = h; }
  } else if (what == MOUSE_LEFT) {
    if (h >= 0) { s_focus = h; if (h < GAME_COUNT) s_lastGameFocus = h; activate(); }
  } else if (what == MOUSE_WHEEL_UP) {
    move(-1, 0);
  } else if (what == MOUSE_WHEEL_DOWN) {
    move(1, 0);
  }
}

static void draw_button(int x, int w, const char* label, bool focus, float pulse) {
  fill_a(x, BTN_Y, w, BTN_H, focus ? rgba(150, 30, 30, 235) : rgba(40, 14, 16, 220));
  frame_rect(x, BTN_Y, w, BTN_H, 3, focus ? rgba(255, 190, 70, (int)(170 + 85 * pulse)) : rgba(120, 70, 50, 255));
  text_c(x + w / 2, BTN_Y + (BTN_H - 21) / 2, 3, focus ? rgba(255, 245, 225, 255) : rgba(200, 185, 170, 255), label);
}

const uint32_t* launcher_render(const uint32_t* menuCanvas, int* w, int* h) {
  // background: dark red-black gradient with a glow behind the title
  for (int y = 0; y < CH; y++) {
    float t = (float)y / CH;
    int r = (int)(26 * (1 - t) + 5), g = (int)(6 * (1 - t) + 2), b = (int)(8 * (1 - t) + 4);
    uint32_t c = rgba(r, g, b, 255);
    for (int x = 0; x < CW; x++) s_canvas[y * CW + x] = c;
  }
  for (int y = 0; y < 140; y++)
    for (int x = 0; x < CW; x++) {
      float dx = (x - CW / 2) / 520.0f, dy = (y - 62) / 70.0f, d = dx * dx + dy * dy;
      if (d < 1) blend_px(&s_canvas[y * CW + x], rgba(170, 25, 20, (int)(90 * (1 - d))));
    }
  float pulse = 0.5f + 0.5f * sinf(SDL_GetTicks() / 260.0f);
  text_c(CW / 2, 30, 9, rgba(255, 200, 80, 255), "DOUBLE DRAGON");
  text_c(CW / 2, 104, 3, rgba(235, 225, 215, 255), "NES COLLECTION");

  for (int i = 0; i < GAME_COUNT; i++) {
    int ax = ART_X0 + i * (ART_W + ART_GAP);
    bool focus = s_focus == i, ok = !s_problem[i];
    int lift = focus ? 8 : 0, ay = ART_Y - lift;
    fill_a(ax + 10, ay + 12, ART_W, ART_H, rgba(0, 0, 0, 150));  // shadow
    if (s_art[i]) {
      for (int y = 0; y < ART_H; y++) {
        uint32_t* d = &s_canvas[(ay + y) * CW + ax];
        const uint32_t* s = &s_art[i][y * ART_W];
        for (int x = 0; x < ART_W; x++) {
          uint32_t c = s[x];
          int r = c & 255, g = (c >> 8) & 255, b = (c >> 16) & 255;
          if (!ok) { int l = (r * 3 + g * 6 + b) / 10 / 3; r = g = b = l; }
          else if (!focus) { r = r * 70 / 100; g = g * 70 / 100; b = b * 70 / 100; }
          d[x] = rgba(r, g, b, 255);
        }
      }
    } else {
      fill(ax, ay, ART_W, ART_H, rgba(30, 20, 22, 255));
      text_c(ax + ART_W / 2, ay + ART_H / 2 - 30, 3, rgba(200, 170, 120, 255), kLine1[i]);
      text_c(ax + ART_W / 2, ay + ART_H / 2 + 6, 2, rgba(150, 130, 110, 255), "(no box art)");
    }
    if (focus) frame_rect(ax - 5, ay - 5, ART_W + 10, ART_H + 10, 5, rgba(255, 190, 70, (int)(150 + 105 * pulse)));
    else frame_rect(ax - 2, ay - 2, ART_W + 4, ART_H + 4, 2, rgba(90, 60, 50, 255));
    if (!ok) {
      fill_a(ax, ay + ART_H / 2 - 34, ART_W, 68, rgba(0, 0, 0, 200));
      text_c(ax + ART_W / 2, ay + ART_H / 2 - 22, 3, rgba(255, 110, 90, 255), "ROM NOT FOUND");
      text_c(ax + ART_W / 2, ay + ART_H / 2 + 8, 2, rgba(200, 185, 170, 255), "see README");
    }
    uint32_t tc = !ok ? rgba(120, 110, 105, 255) : focus ? rgba(255, 220, 120, 255) : rgba(220, 210, 200, 255);
    text_c(ax + ART_W / 2, TITLE_Y, 3, tc, kLine1[i]);
    if (kLine2[i][0]) text_c(ax + ART_W / 2, TITLE_Y + 30, 2, ok ? (focus ? rgba(240, 200, 120, 255) : rgba(180, 170, 160, 255)) : tc, kLine2[i]);
  }

  draw_button(BTN_SET_X, BTN_SET_W, "SETTINGS", s_focus == F_SETTINGS, pulse);
  draw_button(BTN_QUIT_X, BTN_QUIT_W, "QUIT", s_focus == F_QUIT, pulse);
  text_c(CW / 2, 760, 2, rgba(150, 140, 130, 255),
         "ARROWS / D-PAD: CHOOSE    ENTER / A / CLICK: PLAY    F2 / L3+R3: SETTINGS");
  text_c(CW / 2, 786, 2, rgba(110, 100, 95, 255), "SETTINGS APPLY TO ALL THREE GAMES");

  // the settings menu / toasts on top (3x)
  if (menuCanvas) {
    if (menu_is_open())
      for (int i = 0; i < CW * CH; i++) {
        uint32_t c = s_canvas[i];
        s_canvas[i] = rgba((c & 255) * 45 / 100, ((c >> 8) & 255) * 45 / 100, ((c >> 16) & 255) * 45 / 100, 255);
      }
    for (int y = 0; y < CH; y++) {
      const uint32_t* src = &menuCanvas[(y / 3) * MENU_W];
      uint32_t* d = &s_canvas[y * CW];
      for (int x = 0; x < CW; x++) {
        uint32_t s = src[x / 3];
        if (s >> 24) blend_px(&d[x], s);
      }
    }
  }
  *w = CW;
  *h = CH;
  return s_canvas;
}
