#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <SDL.h>
#include "config.h"

Settings g_set;

const char* const g_nesButtonNames[NES_BUTTONS] = {
  "A", "B", "Select", "Start", "Up", "Down", "Left", "Right", "Turbo A", "Turbo B"};
static const char* const kIniButton[NES_BUTTONS] = {
  "A", "B", "Select", "Start", "Up", "Down", "Left", "Right", "TurboA", "TurboB"};
const char* const g_hotkeyNames[HK_COUNT] = {
  "Save state", "Load state", "Fast forward", "Rewind", "Screenshot"};
const int g_hotkeyChoices[HOTKEY_CHOICES] = {
  -1, SDL_SCANCODE_F1, SDL_SCANCODE_F3, SDL_SCANCODE_F4, SDL_SCANCODE_F5, SDL_SCANCODE_F6,
  SDL_SCANCODE_F7, SDL_SCANCODE_F8, SDL_SCANCODE_F9, SDL_SCANCODE_F10, SDL_SCANCODE_F12};

int settings_sample_rate(int sr) { return sr == SR_44100 ? 44100 : sr == SR_96000 ? 96000 : 48000; }
// extra scanlines of CPU time in vblank: 1 = +1 frame of CPU (2x), 2 = 3x, 3 = 4x
int g_wsNoExtend;
int ws_effective(void) {
  if (g_set.widescreen != WS_EXTEND || !g_wsNoExtend) return g_set.widescreen;
  return g_set.wsFallback == WSF_ZOOM ? WS_ZOOM : g_set.wsFallback == WSF_BARS ? WS_EXTEND : WS_STRETCH;
}

int settings_overclock_lines(int oc) { return oc <= 0 ? 0 : oc * 262; }

void settings_defaults(Settings* s) {
  memset(s, 0, sizeof(*s));
  s->fullscreen = 1;               // first launch: exclusive fullscreen at the desktop's resolution / refresh
  s->fsMode = FS_EXCLUSIVE;
  s->fsResolution = RES_WINDOW;
  s->refreshRate = RATE_DESKTOP;
  s->windowScale = 4;
  s->vsync = 1;
  s->syncMode = SYNC_AUTO;
  s->hzMode = HZ_REPEAT;
  s->renderRes = RES_WINDOW;
  s->aspect = ASPECT_4_3;
  s->widescreen = WS_OFF;
  s->wsFallback = WSF_STRETCH;
  s->border = 1;
  s->filter = FILTER_SHARP;
  s->shader = SH_CLEAN;
  s->scanlines = 55;
  s->mask = 35;
  s->bloom = 25;
  s->vignette = 15;
  s->brightness = 100;
  s->contrast = 100;
  s->saturation = 100;
  s->gamma = 100;
  s->colorCorrect = 1;
  s->noSpriteLimit = 1;
  s->smoothScroll = 1;
  s->overclock = 1;
  s->turboRate = 15;
  s->audio = 1;
  s->volume = 80;
  s->sampleRate = SR_48000;
  s->latency = LAT_NORMAL;
  s->stickDeadzone = 35;
  s->padFastRewind = PADB_TRIGGERS;
  s->padStates = PADB_SHOULDERS;
  for (int p = 0; p < 2; p++)
    for (int b = 0; b < NES_BUTTONS; b++) s->key[p][b] = s->key2[p][b] = s->pad[p][b] = -1;
  static const int keys[NES_BUTTONS] = {
    SDL_SCANCODE_X, SDL_SCANCODE_Z, SDL_SCANCODE_RSHIFT, SDL_SCANCODE_RETURN,
    SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT,
    SDL_SCANCODE_S, SDL_SCANCODE_A};
  static const int keysP2[NES_BUTTONS] = {
    SDL_SCANCODE_G, SDL_SCANCODE_F, SDL_SCANCODE_Q, SDL_SCANCODE_E,
    SDL_SCANCODE_I, SDL_SCANCODE_K, SDL_SCANCODE_J, SDL_SCANCODE_L,
    SDL_SCANCODE_T, SDL_SCANCODE_R};
  // NES layout on a modern pad: A = south, B = west, turbo on the other two face buttons
  static const int pads[NES_BUTTONS] = {
    SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_X, SDL_CONTROLLER_BUTTON_BACK, SDL_CONTROLLER_BUTTON_START,
    SDL_CONTROLLER_BUTTON_DPAD_UP, SDL_CONTROLLER_BUTTON_DPAD_DOWN, SDL_CONTROLLER_BUTTON_DPAD_LEFT,
    SDL_CONTROLLER_BUTTON_DPAD_RIGHT, SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_Y};
  memcpy(s->key[0], keys, sizeof(keys));
  memcpy(s->key[1], keysP2, sizeof(keysP2));
  s->key2[0][NES_START] = SDL_SCANCODE_SPACE;
  memcpy(s->pad[0], pads, sizeof(pads));
  memcpy(s->pad[1], pads, sizeof(pads));
  s->hotkey[HK_SAVE] = SDL_SCANCODE_F5;
  s->hotkey[HK_LOAD] = SDL_SCANCODE_F7;
  s->hotkey[HK_REWIND] = SDL_SCANCODE_F3;
  s->hotkey[HK_FAST] = SDL_SCANCODE_F4;
  s->hotkey[HK_SCREENSHOT] = SDL_SCANCODE_F12;
}

typedef struct { const char* name; int* v; int lo, hi; } IntOpt;

static IntOpt* opts(int* n) {
  static IntOpt o[64];
  static int count;
  if (!count) {
    Settings* s = &g_set;
#define O(nm, f, lo, hi) o[count++] = (IntOpt){nm, &s->f, lo, hi}
    O("fullscreen", fullscreen, 0, 1); O("fullscreen_mode", fsMode, 0, FS_MODES - 1);
    O("fullscreen_resolution", fsResolution, 0, RES_MODES - 1); O("refresh_rate", refreshRate, 0, RATE_MODES - 1);
    O("window_scale", windowScale, 1, 8); O("vsync", vsync, 0, 1);
    O("sync_mode", syncMode, 0, SYNC_MODES - 1); O("high_refresh_mode", hzMode, 0, HZ_MODES - 1);
    O("render_resolution", renderRes, 0, RES_MODES - 1);
    O("aspect", aspect, 0, ASPECT_MODES - 1); O("integer_scale", integerScale, 0, 1);
    O("widescreen", widescreen, 0, WS_MODES - 1); O("widescreen_fallback", wsFallback, 0, WSF_MODES - 1); O("border", border, 0, 1); O("show_fps", showFps, 0, 1);
    O("filter", filter, 0, FILTER_MODES - 1); O("shader", shader, 0, SH_MODES - 1);
    O("scanlines", scanlines, 0, 100); O("mask", mask, 0, 100); O("curvature", curvature, 0, 100);
    O("bloom", bloom, 0, 100); O("vignette", vignette, 0, 100); O("frame_blend", frameBlend, 0, 100);
    O("brightness", brightness, 50, 150); O("contrast", contrast, 50, 150);
    O("saturation", saturation, 0, 200); O("gamma", gamma, 50, 150); O("color_correction", colorCorrect, 0, 1);
    O("no_sprite_limit", noSpriteLimit, 0, 1); O("smooth_scrolling", smoothScroll, 0, 1);
    O("last_game", lastGame, 0, GAME_COUNT - 1); O("overclock", overclock, 0, 3); O("turbo_rate", turboRate, 5, 30);
    O("audio", audio, 0, 1); O("volume", volume, 0, 100);
    O("sample_rate", sampleRate, 0, SR_MODES - 1); O("audio_latency", latency, 0, LAT_MODES - 1);
    O("stick_deadzone", stickDeadzone, 0, 100);
    O("pad_fast_rewind", padFastRewind, 0, PADB_MODES - 1); O("pad_save_load", padStates, 0, PADB_MODES - 1);
#undef O
  }
  *n = count;
  return o;
}

static char* trim(char* p) {
  while (isspace((unsigned char)*p)) p++;
  char* e = p + strlen(p);
  while (e > p && isspace((unsigned char)e[-1])) *--e = 0;
  return p;
}

void settings_fix_pad_binds(int* changed) {
  int* other = changed == &g_set.padStates ? &g_set.padFastRewind : &g_set.padStates;
  if (*changed != PADB_OFF && *other == *changed)
    *other = *changed == PADB_TRIGGERS ? PADB_SHOULDERS : PADB_TRIGGERS;
}

static int hotkey_index(int sc) {
  for (int i = 0; i < HOTKEY_CHOICES; i++) if (g_hotkeyChoices[i] == sc) return i;
  return -1;
}

void settings_cycle_hotkey(int h, int dir) {
  int old = g_set.hotkey[h], i = hotkey_index(old);
  if (i < 0) i = 0;
  i = (i + dir + HOTKEY_CHOICES) % HOTKEY_CHOICES;
  int v = g_hotkeyChoices[i];
  for (int o = 0; o < HK_COUNT; o++)
    if (o != h && v >= 0 && g_set.hotkey[o] == v) g_set.hotkey[o] = old;
  g_set.hotkey[h] = v;
}

// keys from older settings files that are no longer allowed go back to the defaults; duplicates are cleared
static void fix_hotkeys(void) {
  Settings d;
  settings_defaults(&d);
  for (int h = 0; h < HK_COUNT; h++) {
    if (hotkey_index(g_set.hotkey[h]) < 0) g_set.hotkey[h] = d.hotkey[h];
    for (int o = 0; o < h; o++)
      if (g_set.hotkey[h] >= 0 && g_set.hotkey[o] == g_set.hotkey[h]) g_set.hotkey[h] = -1;
  }
}

void settings_load(const char* path) {
  settings_defaults(&g_set);
  FILE* f = fopen(path, "r");
  if (!f) return;
  char line[1400];
  int n;
  IntOpt* o = opts(&n);
  while (fgets(line, sizeof(line), f)) {
    char* p = trim(line);
    if (!*p || *p == '#' || *p == ';' || *p == '[') continue;
    char* eq = strchr(p, '=');
    if (!eq) continue;
    *eq = 0;
    char* k = trim(p);
    char* v = trim(eq + 1);
    bool done = false;
    for (int gi = 0; gi < GAME_COUNT && !done; gi++) {
      char nm[32];
      snprintf(nm, sizeof(nm), "rom_%s", g_games[gi].id);
      if (!strcmp(k, nm)) { snprintf(g_set.romPath[gi], sizeof(g_set.romPath[gi]), "%s", v); done = true; }
    }
    for (int i = 0; i < n && !done; i++) {
      if (!strcmp(k, o[i].name)) {
        int x = atoi(v);
        *o[i].v = x < o[i].lo ? o[i].lo : (x > o[i].hi ? o[i].hi : x);
        done = true;
      }
    }
    for (int pl = 0; pl < 2 && !done; pl++) {
      for (int b = 0; b < NES_BUTTONS && !done; b++) {
        char nm[64];
        snprintf(nm, sizeof(nm), "p%d_key_%s", pl + 1, kIniButton[b]);
        if (!SDL_strcasecmp(k, nm)) { g_set.key[pl][b] = *v ? (int)SDL_GetScancodeFromName(v) : -1; done = true; break; }
        snprintf(nm, sizeof(nm), "p%d_key2_%s", pl + 1, kIniButton[b]);
        if (!SDL_strcasecmp(k, nm)) { g_set.key2[pl][b] = *v ? (int)SDL_GetScancodeFromName(v) : -1; done = true; break; }
        snprintf(nm, sizeof(nm), "p%d_pad_%s", pl + 1, kIniButton[b]);
        if (!SDL_strcasecmp(k, nm)) { g_set.pad[pl][b] = *v ? (int)SDL_GameControllerGetButtonFromString(v) : -1; done = true; break; }
      }
    }
    for (int h = 0; h < HK_COUNT && !done; h++) {
      char nm[64];
      snprintf(nm, sizeof(nm), "hotkey_%s", g_hotkeyNames[h]);
      for (char* q = nm; *q; q++) if (*q == ' ') *q = '_';
      if (!SDL_strcasecmp(k, nm)) { g_set.hotkey[h] = *v ? (int)SDL_GetScancodeFromName(v) : -1; done = true; }
    }
  }
  fclose(f);
  settings_fix_pad_binds(&g_set.padFastRewind);
  fix_hotkeys();
}

void settings_save(const char* path) {
  FILE* f = fopen(path, "w");
  if (!f) return;
  int n;
  IntOpt* o = opts(&n);
  fprintf(f, "# Double Dragon NES Collection settings (shared by all three games). Everything here is also in\n"
             "# the settings menu (on the game selection screen, or F2 / L3+R3 in a game).\n");
  fprintf(f, "[roms]\n");
  for (int gi = 0; gi < GAME_COUNT; gi++) fprintf(f, "rom_%s = %s\n", g_games[gi].id, g_set.romPath[gi]);
  fprintf(f, "\n[options]\n");
  for (int i = 0; i < n; i++) fprintf(f, "%s = %d\n", o[i].name, *o[i].v);
  fprintf(f, "\n[input]\n# keyboard: SDL key names, gamepad: SDL controller button names (a, b, x, y, back, start,\n"
             "# leftshoulder, rightshoulder, dpup, ...). Leave empty to unbind.\n");
  for (int pl = 0; pl < 2; pl++) {
    for (int b = 0; b < NES_BUTTONS; b++) {
      fprintf(f, "p%d_key_%s = %s\n", pl + 1, kIniButton[b], g_set.key[pl][b] >= 0 ? SDL_GetScancodeName(g_set.key[pl][b]) : "");
      fprintf(f, "p%d_key2_%s = %s\n", pl + 1, kIniButton[b], g_set.key2[pl][b] >= 0 ? SDL_GetScancodeName(g_set.key2[pl][b]) : "");
      const char* pn = g_set.pad[pl][b] >= 0 ? SDL_GameControllerGetStringForButton(g_set.pad[pl][b]) : NULL;
      fprintf(f, "p%d_pad_%s = %s\n", pl + 1, kIniButton[b], pn ? pn : "");
    }
  }
  for (int h = 0; h < HK_COUNT; h++) {
    char nm[64];
    snprintf(nm, sizeof(nm), "hotkey_%s", g_hotkeyNames[h]);
    for (char* q = nm; *q; q++) if (*q == ' ') *q = '_';
    fprintf(f, "%s = %s\n", nm, g_set.hotkey[h] >= 0 ? SDL_GetScancodeName(g_set.hotkey[h]) : "");
  }
  fclose(f);
}
