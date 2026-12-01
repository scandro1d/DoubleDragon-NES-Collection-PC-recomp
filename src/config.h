// User settings (ddcollection.ini next to the executable), shared by all three games.
#pragma once
#include <stdbool.h>
#include "games.h"

// NES buttons in controller shift order, then the turbo buttons
enum { NES_A, NES_B, NES_SELECT, NES_START, NES_UP, NES_DOWN, NES_LEFT, NES_RIGHT,
       NES_TURBO_A, NES_TURBO_B, NES_BUTTONS };
// rebindable keyboard hotkeys, each on one of F1, F3-F10, F12 (F2 = menu and F11 = fullscreen are fixed)
enum { HK_SAVE, HK_LOAD, HK_FAST, HK_REWIND, HK_SCREENSHOT, HK_COUNT };
#define HOTKEY_CHOICES 11
extern const int g_hotkeyChoices[HOTKEY_CHOICES];  // -1 (off), then the allowed F keys
// gamepad buttons for fast forward / rewind and save / load state
enum { PADB_OFF, PADB_TRIGGERS, PADB_SHOULDERS, PADB_MODES };

enum { WS_OFF, WS_EXTEND, WS_STRETCH, WS_ZOOM, WS_MODES };
enum { WSF_STRETCH, WSF_ZOOM, WSF_BARS, WSF_MODES };
// the widescreen mode in effect: the setting, with extended view swapped for the fallback in a
// game that cannot extend (g_wsNoExtend, set by the frontend when a game starts)
extern int g_wsNoExtend;
int ws_effective(void);
enum { FILTER_NEAREST, FILTER_SHARP, FILTER_BILINEAR, FILTER_SMOOTH, FILTER_MODES };
enum { SH_CLEAN, SH_CRT_APERTURE, SH_CRT_SLOT, SH_CRT_SHADOW, SH_SCANLINES, SH_LCD, SH_COMPOSITE, SH_MODES };
enum { ASPECT_4_3, ASPECT_SQUARE, ASPECT_STRETCH, ASPECT_MODES };
enum { SYNC_AUTO, SYNC_TIMED, SYNC_MODES };
enum { HZ_REPEAT, HZ_BFI, HZ_BLEND, HZ_MODES };
enum { RES_WINDOW, RES_1080, RES_1440, RES_2160, RES_MODES };
enum { FS_BORDERLESS, FS_EXCLUSIVE, FS_MODES };
enum { RATE_DESKTOP, RATE_60, RATE_120, RATE_144, RATE_240, RATE_MODES };
enum { SR_44100, SR_48000, SR_96000, SR_MODES };
enum { LAT_LOW, LAT_NORMAL, LAT_SAFE, LAT_MODES };

typedef struct Settings {
  // display
  int fullscreen;        // 0 window, 1 fullscreen
  int fsMode;            // FS_*: borderless desktop or exclusive (picks resolution + refresh rate)
  int fsResolution;      // RES_*: exclusive-mode resolution (RES_WINDOW = desktop size)
  int refreshRate;       // RATE_*: exclusive-mode refresh rate
  int windowScale;       // 1..8
  int vsync;
  int syncMode;          // SYNC_*
  int hzMode;            // HZ_*: what extra refreshes show on 120 Hz+ displays
  int renderRes;         // RES_*: resolution the screen effects are rendered at (supersampling)
  int aspect;            // ASPECT_*
  int integerScale;
  int widescreen;        // WS_*
  int wsFallback;        // WSF_*: used instead of extended view in a game that cannot extend (all three can now; not in the menu)
  int border;            // 0 black, 1 blurred game image behind the picture
  int showFps;
  // image
  int filter, shader, scanlines, mask, curvature, bloom, vignette, frameBlend;
  int brightness, contrast, saturation, gamma, colorCorrect;
  // game
  int noSpriteLimit;     // remove sprite flicker
  int smoothScroll;      // 120 Hz+: in-between refreshes show the background scrolled part way
  int overclock;         // 0 off, 1..3: extra CPU time per frame (removes slowdown)
  int turboRate;         // turbo presses per second (5..30)
  // audio
  int audio;
  int volume;            // 0..100
  int sampleRate;        // SR_*      (restart)
  int latency;           // LAT_*     (restart)
  // input: SDL scancodes / SDL game controller buttons (-1 = unbound), per player
  int key[2][NES_BUTTONS];
  int key2[2][NES_BUTTONS];
  int pad[2][NES_BUTTONS];
  int hotkey[HK_COUNT];
  int stickDeadzone;     // 0..100
  int padFastRewind;     // PADB_*: right = fast forward, left = rewind (held)
  int padStates;         // PADB_*: right = save state, left = load state
  // misc
  char romPath[GAME_COUNT][1024];  // where each game's ROM was found
  int lastGame;          // selected in the game selection last time
} Settings;

extern Settings g_set;
extern const char* const g_nesButtonNames[NES_BUTTONS];
extern const char* const g_hotkeyNames[HK_COUNT];

void settings_defaults(Settings* s);
void settings_load(const char* path);
void settings_save(const char* path);
int settings_sample_rate(int sr);
int settings_overclock_lines(int oc);
// the two gamepad options can't share buttons: after one changes, move the other off them
void settings_fix_pad_binds(int* changed);
// move hotkey h to the next / previous allowed key; a key another hotkey had is swapped onto it
void settings_cycle_hotkey(int h, int dir);
