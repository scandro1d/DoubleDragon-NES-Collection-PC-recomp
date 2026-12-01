// Double Dragon II and III: true 16:9 extended view.
//
// Like Double Dragon (1) these games use horizontal mirroring, so video memory holds one screen's
// width of level. Unlike it, II and III (one Technos engine) keep their levels as plain screens in
// ROM, which this module reads directly (nothing of the game runs or changes). Addresses for II,
// then III (the Cfg tables below):
//   level      $0422 / $00F3; the word at C933 / C8AB + 2 * level points to its screen grid
//   grid       4 screens wide, one byte per 256 x 240 screen: index = screenY * 4 + screenX
//   screen     record at C9D8 + 10 * id / C966 + 8 * id: [0,1] its row pointers, [2,3] its 64 byte
//              attribute table, [4] palette set, [5] first CHR bank, [9] / [7] the 16 KB PRG
//              bank (at $8000) all of those are in. III swaps some screens for the next one
//              while $35 bit 3 is set (the table at C92A says which).
//   world Y counts upwards; screen row 29 is the bottom one. Even screen rows are in nametable
//   $2800, odd ones in $2000 (the games' row address tables).
// RAM: camera X $D0 / $87, camera Y $D2 / $89 (bottom of the view; the top is + $EF), the camera's
// left limit $04A8 / $04F6, the CHR set loaded $049C / $04EE, II's palette set $048F.
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include "nes.h"
#include "rt.h"
#include "cpu_rt.h"
#include "widescreen.h"
#include "dd23_wide.h"

typedef struct Cfg {
  uint16_t level, grids, desc;   // level number (RAM), grid pointers, screen records (fixed bank)
  int descSize, bankAt, levels;  // record size, its PRG bank byte, number of levels
  uint16_t swapTab, swapRam;     // III: screens replaced by the next one while swapRam bit 3 is set
  uint16_t camX, camY, minX, chr, palSet;  // RAM (palSet 0: III changes palettes only at a level's start)
  uint16_t objXl, objXh, objYl, objYh, objZl, objZh;          // object arrays (RAM)
  uint16_t clampDone;            // where the player clamp continues (its vertical part)
} Cfg;
static const Cfg kDD2 = {0x422, 0xC933, 0xC9D8, 10, 9, 12, 0, 0, 0xD0, 0xD2, 0x4A8, 0x49C, 0x48F,
                         0x77, 0x80, 0x92, 0x9B, 0xAD, 0xB6, 0x833D};
static const Cfg kDD3 = {0xF3, 0xC8AB, 0xC966, 8, 7, 15, 0xC92A, 0x35, 0x87, 0x89, 0x4F6, 0x4EE, 0,
                         0xB7, 0xC1, 0xCB, 0xD5, 0xDF, 0xE9, 0x8556};
static const Cfg* K = &kDD2;

static bool s_on;          // attached (Double Dragon II or III is running)
static bool s_valid;       // the level read from ROM matches what the game draws
static int s_cam, s_camY;  // camera when the last frame ended (what the next frame shows)
static int s_split = 240;  // first line of the status bar
static int s_checkIn;      // frames until the next self-check
static int s_lo, s_hi;     // world X range shown: [s_lo, s_hi)
static int s_level;
static uint8_t s_chr, s_palSet;

static inline int floordiv(int v, int d) { return v >= 0 ? v / d : -((-v + d - 1) / d); }
static int ram16(uint16_t a) { return (g_ram[a + 1] << 8) | g_ram[a]; }
static int cam_x(void) { return ram16(K->camX); }
static int cam_y(void) { return ram16(K->camY); }

static uint8_t rom_fixed(uint16_t a) { return cart_prg_byte(g_nbanks8 - 2 + ((a >> 13) & 1), a); }
static uint8_t rom(int bank16, uint16_t a) {
  if (a >= 0xC000) return rom_fixed(a);
  if (a < 0x8000) return 0;
  return cart_prg_byte(bank16 * 2 + ((a >> 13) & 1), a);
}

typedef struct Screen { uint8_t bank, palSet, chr; uint16_t rows, attr; } Screen;

static bool screen_at(int sx, int sy, Screen* s) {
  if (sx < 0 || sx > 3 || sy < 0 || sy > 15 || s_level < 0 || s_level >= K->levels) return false;
  uint16_t grid = rom_fixed(K->grids + 2 * s_level) | (rom_fixed(K->grids + 2 * s_level + 1) << 8);
  if (grid < 0xC000) return false;
  int id = rom_fixed(grid + sy * 4 + sx);
  if (id == 0) return false;
  if (K->swapTab && (g_ram[K->swapRam] & 8) && rom_fixed(K->swapTab + id)) id++;
  uint16_t d = K->desc + id * K->descSize;
  s->bank = rom_fixed(d + K->bankAt);
  if (s->bank * 2 + 1 >= g_nbanks8 - 2) return false;  // not a level screen
  s->rows = rom_fixed(d) | (rom_fixed(d + 1) << 8);
  s->attr = rom_fixed(d + 2) | (rom_fixed(d + 3) << 8);
  s->palSet = rom_fixed(d + 4);
  s->chr = rom_fixed(d + 5);
  if (s->rows < 0x8000 || s->attr < 0x8000) return false;
  return true;
}

// a screen that can be shown next to the current one: a level screen with the graphics loaded now
static bool screen_fits(int sx, int sy, Screen* s) {
  return screen_at(sx, sy, s) && s->chr == s_chr && (!K->palSet || s->palSet == s_palSet);
}

// the tile at world tile column wc, world tile row u (counted upwards)
static bool world_tile(int wc, int u, uint8_t* t, uint8_t* pal) {
  if (wc < 0 || u < 0) return false;
  Screen s;
  int sy = u / 30, mr = 29 - u % 30, col = wc & 31;
  if (!screen_fits(wc >> 5, sy, &s)) return false;
  uint16_t rp = rom(s.bank, s.rows + mr * 2) | (rom(s.bank, s.rows + mr * 2 + 1) << 8);
  *t = rom(s.bank, rp + col);
  uint8_t a = rom(s.bank, s.attr + (mr >> 2) * 8 + (col >> 2));
  *pal = (a >> (((mr >> 1) & 1) * 4 + ((col >> 1) & 1) * 2)) & 3;
  return true;
}

// nametable row (0..59) <-> world row: even screen rows are in the lower nametable ($2800)
static int nt_row(int u) { int sy = floordiv(u, 30); return ((sy & 1) ? 0 : 30) + 29 - (u - sy * 30); }
static int world_row(int r) {
  int k = 29 - r % 30, want = r >= 30 ? 0 : 1;  // the screen row's parity
  int uc = floordiv(s_camY + 0xEF - 96, 8);    // the middle of the playfield
  int best = INT_MIN;
  for (int sy = floordiv(uc, 30) - 2; sy <= floordiv(uc, 30) + 2; sy++) {
    if ((sy & 1) != want) continue;
    int u = sy * 30 + k;
    if (best == INT_MIN || abs(u - uc) < abs(best - uc)) best = u;
  }
  return best;
}

// how many of the playfield's tiles in world columns c0..c1 match video memory
static void compare(int c0, int c1, int* rows, int* same) {
  *rows = *same = 0;
  int top = s_camY + 0xEF;
  for (int y = 16; y <= s_split - 16; y += 8) {
    int u = floordiv(top - y, 8), r = nt_row(u);
    for (int wc = c0; wc <= c1; wc++) {
      uint8_t t, pal;
      if (!world_tile(wc, u, &t, &pal)) continue;
      (*rows)++;
      *same += g_m.ppu.nt[(r / 30) * 0x400 + (r % 30) * 32 + (wc & 31)] == t;
    }
  }
}

static bool self_check(void) {
  int rows, same, c = floordiv(s_cam, 8);
  compare(c + 4, c + 28, &rows, &same);
  return rows >= 64 && same * 10 >= rows * 9;  // (doors and other animated parts may differ)
}

static void frame_end(void) {
  if (!s_on || g_m.mirror != MIRROR_HORZ || !g_ppuEnh.ext) { s_valid = false; if (g_wsSideCount) ws_side_clear(); return; }
  // the status bar: the first line below the middle that does not continue the playfield
  s_split = 240;
  for (int y = 101; y < 240; y++) {
    int a = g_lineScrollY[y - 1], b = g_lineScrollY[y];
    if (a < 0 || b != (a + 1) % 480 || g_lineScroll[y] != g_lineScroll[y - 1]) { s_split = y; break; }
  }
  s_cam = cam_x();
  s_camY = cam_y();
  s_level = g_ram[K->level];
  s_chr = g_ram[K->chr];
  s_palSet = K->palSet ? g_ram[K->palSet] : 0;
  // the level beside the screen: left down to the camera's limit, right as far as the screens
  // next to the one in view fit (the camera's right limit moves on as fights are won)
  int sy = floordiv(floordiv(s_camY + 0xEF - 96, 8), 30);
  int minX = ram16(K->minX);
  Screen sc;
  s_lo = s_cam & ~255;
  while (s_lo > minX && s_lo > 0 && screen_fits((s_lo >> 8) - 1, sy, &sc)) s_lo -= 256;
  if (s_lo < minX) s_lo = minX;
  s_hi = (s_cam + 255) & ~255;
  while (screen_fits(s_hi >> 8, sy, &sc)) s_hi += 256;
  if (s_hi < s_cam + 256) s_hi = s_cam + 256;
  if (s_lo > s_cam) s_lo = s_cam;
  if (--s_checkIn <= 0) { s_valid = self_check(); s_checkIn = s_valid ? 30 : 1; }
  if (!s_valid && g_wsSideCount) ws_side_clear();
}

// Run at the first line of every frame (after the game's vblank updates): a scene change blanks
// the sides on its very first frame instead of showing the old level beside the new picture.
static bool still_matches(int wx0) {
  int rows, same, c = floordiv(wx0, 8);
  compare(c + 4, c + 28, &rows, &same);
  return rows < 64 || same * 100 >= rows * 85;
}

static bool line(int y, int scrollX, int* worldX) {
  static int s_lastY = INT_MAX;
  bool first = y <= s_lastY;
  s_lastY = y;
  if (!s_valid || y >= s_split) return false;
  int d = ((scrollX - s_cam) & 255);
  if (d >= 128) d -= 256;
  *worldX = s_cam + d;
  if (first && !still_matches(*worldX)) {
    s_valid = false;
    s_checkIn = 1;
    ws_side_clear();
    return false;
  }
  return true;
}

static bool tile(int wc, int r, uint8_t* t, uint8_t* pal) {
  if (r < 0 || r >= 60) return false;
  if (wc * 8 < s_lo || wc * 8 >= s_hi) return false;
  return world_tile(wc, world_row(r), t, pal);
}

static const WsProvider kProvider = {line, tile};

// ------------------------------------------------------------------ sprites and the players
// The world X range on show (the screen plus the sides), when the sides show the level
static bool view_range(int* lo, int* hi) {
  int ext = g_ppuEnh.ext;
  if (!s_on || !s_valid || ext <= 0 || g_m.mirror != MIRROR_HORZ) return false;
  int cam = cam_x();
  *lo = cam - ext;
  *hi = cam + 256 + ext;
  if (*lo < s_lo) *lo = s_lo;
  if (*hi > s_hi) *hi = s_hi;
  return *lo <= cam && *hi >= cam + 256;
}

// II E7A9 / III DBDB: the game starts its sprite list
static void spr_begin(void) {
  if (!s_on) return;
  if (s_valid) ws_side_begin();
  else ws_side_clear();
}

// II EAB4 / III DE95: a sprite piece's screen X is $1F (low) and A (high), about to be tested
// against the 256 px screen. One past the edge is left out by the game; here it goes to the side
// areas, with the OAM Y worked out as the game does next (object Y + height + 13 + the piece's Y
// offset, from the bottom of the view; out below $48). X: its OAM slot, tile and attributes set.
static void spr_cull(void) {
  if (!s_on || !s_valid || g_ppuEnh.ext <= 0) return;
  int x = (int16_t)((C.a << 8) | g_ram[0x1F]);
  int ext = g_ppuEnh.ext;
  if ((x >= 0 && x < 256) || x <= -ext - 8 || x >= 256 + ext) return;
  int o = g_ram[0x1A];
  int y = ((g_ram[K->objYh + o] << 8) | g_ram[K->objYl + o]) + ((g_ram[K->objZh + o] << 8) | g_ram[K->objZl + o]);
  uint16_t pp = (uint16_t)(g_ram[0x2F] | (g_ram[0x30] << 8));
  y = (y & 0xffff) + 0x13 + (int8_t)RD((uint16_t)(pp + g_ram[0x0C] + 1));
  y = (y - cam_y()) & 0xffff;  // (the game keeps 16 bits)
  if (y > 255 || y < 0x48) return;
  ws_side_add(x, 0xFF - y, g_ram[0x201 + C.x], g_ram[0x202 + C.x]);
}

// II 82F5 / III 850E (bank 12, object $3B = player 1 or 2): keeps the player within camera
// X + $10 .. + $EF. With the sides on, the same margins apply to the wider view (and the level's
// ends). Returns 833D / 8556 (the vertical part of the routine) when done here.
static int p_clamp(void) {
  int lo, hi, o = g_ram[0x3B];
  if (o > 1 || !view_range(&lo, &hi)) return -1;
  lo += 0x10;
  hi -= 0x11;
  int x = (g_ram[K->objXh + o] << 8) | g_ram[K->objXl + o];
  if (x < lo) x = lo;
  if (x > hi) x = hi;
  g_ram[K->objXl + o] = (uint8_t)x;
  g_ram[K->objXh + o] = (uint8_t)(x >> 8);
  C.x = (uint8_t)o;
  return K->clampDone;
}

// II D0E6 / III CE02: with three or more characters at about the same depth, the game reverses
// its finished sprite list (on some frames) so that the 8 sprites a line limit drops a different
// one each time. Its own list is nearest first, so the steady order has to know which frames
// are reversed: guessing from the tiles can lock onto the wrong one and put far characters in
// front of near ones.
static void list_begin(void) { ws_spr_reversed(false); }
void dd2_oam_rev_hook(void) { ws_spr_reversed(true); }
void dd3_oam_rev_hook(void) { ws_spr_reversed(true); }

void dd2_spr_begin_hook(void) { list_begin(); if (K == &kDD2) spr_begin(); }
void dd2_spr_cull_hook(void) { if (K == &kDD2) spr_cull(); }
int dd2_p_clamp_hook(void) { return K == &kDD2 ? p_clamp() : -1; }
void dd3_spr_begin_hook(void) { list_begin(); if (K == &kDD3) spr_begin(); }
void dd3_spr_cull_hook(void) { if (K == &kDD3) spr_cull(); }
int dd3_p_clamp_hook(void) { return K == &kDD3 ? p_clamp() : -1; }

void dd23_wide_attach(int game) {
  bool on = game == 1 || game == 2;
  if (on) K = game == 1 ? &kDD2 : &kDD3;
  if (!on && g_wsProvider != &kProvider) { s_on = false; return; }
  s_on = on;
  s_valid = false;
  s_checkIn = 0;
  g_wsProvider = on ? &kProvider : NULL;
  g_rtFrameHook = on ? frame_end : NULL;
  g_ppuEnh.hideSprite = NULL;
}

void dd23_wide_reset(void) {
  if (!s_on) return;
  s_checkIn = 0;
  frame_end();
}

// test helper (dd_coretest DD_W23): the module's state
void dd23_wide_debug(int* valid, int* lo, int* hi, int* split, int* rows, int* same) {
  *valid = s_valid; *lo = s_lo; *hi = s_hi; *split = s_split;
  int c = floordiv(cam_x(), 8);
  s_cam = cam_x(); s_camY = cam_y();
  compare(c + 4, c + 28, rows, same);
}
