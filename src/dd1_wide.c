// Double Dragon (1): true 16:9 extended view.
//
// The game uses horizontal mirroring, so video memory only ever holds one screen's width of level:
// each new 8 px column is built just before it scrolls in. There is nothing beside the screen to
// show, so this module asks the game itself. Its column builder (CAC4: world X in $1C/$1D, world Y
// in $1E/$1F, queues 25 tiles into the PPU write queue at $0528) and its attribute builder (C910:
// updates the attribute table copy at $0628-$06A7) are run in the runtime's sandbox for columns
// further out than the game would build them, and the results are kept per world column. Nothing
// the game does is changed: every sandbox run is undone before the game continues.
//
// RAM used: $DB/$DC camera X, $39 its shake offset (the PPU scroll is $DB - $39), $E1/$E2 the
// camera Y the column builder is called with, $3D/$3E mission / area, $E3/$E4 the PPU queue read /
// write index. Routine C991 selects the area's map and bank, as the game's own scroll code does.
#include <limits.h>
#include <string.h>
#include "nes.h"
#include "rt.h"
#include "widescreen.h"
#include "dd1_wide.h"

#define NCOL 128  // cached world columns (a ring; 16 screens of 8 px columns would be 512)
#define ROWS 60   // nametable rows: 0..29 the upper pair ($2000/$2400), 30..59 the lower ($2800)

typedef struct Col {
  int wc;    // world tile column (INT_MIN = empty slot)
  int key;   // area + vertical position it was built for
  uint8_t ok[ROWS], tile[ROWS], pal[ROWS];
} Col;

static Col s_col[NCOL];
static bool s_on;          // attached (Double Dragon is running)
static bool s_valid;       // the predictions match what the game draws (it is in a level)
static int s_key = INT_MIN;
static int s_cam;          // camera X when the last frame ended (what the next frame shows)
static int s_split = 200;  // first line of the status bar (it does not scroll)
static int s_checkIn;      // frames until the next self-check
static int s_minX, s_maxX = INT_MAX;  // the camera's range in this area: the level is [min, max + 256)

static inline int floordiv8(int v) { return v >= 0 ? v >> 3 : -((-v + 7) >> 3); }
static int cam_x(void) { return ((g_ram[0xDC] << 8) | g_ram[0xDB]) - (int8_t)g_ram[0x39]; }
static int cam_y(void) { return (g_ram[0xE2] << 8) | g_ram[0xE1]; }
static int area_key(void) { return (g_ram[0x3D] << 24) ^ (g_ram[0x3E] << 16) ^ (cam_y() >> 3); }

// the camera range the game allows here: its limit routine (CD1B) applied to far-out cameras
static int limit_of(int camX) {
  rt_sandbox_begin();
  g_ram[0xDB] = (uint8_t)camX; g_ram[0xDC] = (uint8_t)(camX >> 8);
  g_ram[0xDF] = (uint8_t)camX; g_ram[0xE0] = (uint8_t)(camX >> 8);
  bool ok = rt_sandbox_call(0xCD1B, 20000);
  int r = (g_ram[0xDC] << 8) | g_ram[0xDB];
  rt_sandbox_end();
  return ok ? r : -1;
}

static void clear(void) {
  for (int i = 0; i < NCOL; i++) s_col[i].wc = INT_MIN;
}

// have the game build world column wc (into a scratch copy of the machine)
static bool build(int wc, Col* c) {
  memset(c->ok, 0, sizeof(c->ok));
  c->wc = wc;
  c->key = s_key;
  if (wc < 0) return true;  // left of the level's start: nothing
  int x = wc * 8, y = cam_y();
  uint8_t shadow[0x80];
  rt_sandbox_begin();
  g_ram[0xE3] = g_ram[0xE4] = 0;  // empty PPU queue: the builder's output starts at $0528
  bool ok = rt_sandbox_call(0xC991, 5000);
  g_ram[0x1C] = (uint8_t)x; g_ram[0x1D] = (uint8_t)(x >> 8);
  g_ram[0x1E] = (uint8_t)(y + 0xE8); g_ram[0x1F] = (uint8_t)((y + 0xE8) >> 8);
  ok = ok && rt_sandbox_call(0xCAC4, 60000);
  // the queue: [hi, lo, (count-1)*2 + vertical, count bytes]...; keep this column's tiles
  int end = g_ram[0xE4], i = 0;
  while (ok && i + 3 <= end) {
    uint8_t hi = g_ram[0x528 + i], lo = g_ram[0x528 + i + 1], ctl = g_ram[0x528 + i + 2];
    if (hi & 0x80) break;  // the queue's other entry kinds: not column data
    int n = (ctl >> 1) + 1, step = (ctl & 1) ? 32 : 1;
    for (int k = 0; k < n && i + 3 + k < 256; k++) {
      int a = ((hi << 8) | lo) + k * step;
      if ((a & 0x3ff) >= 0x3c0 || (a & 31) != (wc & 31) || step != 32) continue;
      int r = ((a >> 11) & 1) * 30 + ((a >> 5) & 31);
      c->tile[r] = g_ram[0x528 + i + 3 + k];
      c->ok[r] = 1;
    }
    i += 3 + n;
  }
  // attributes: the game's attribute table copy, after building this column's
  ok = ok && rt_sandbox_call(0xC991, 5000);
  g_ram[0x1C] = (uint8_t)x; g_ram[0x1D] = (uint8_t)(x >> 8);
  g_ram[0x1E] = (uint8_t)(y + 0x28); g_ram[0x1F] = (uint8_t)((y + 0x28) >> 8);
  ok = ok && rt_sandbox_call(0xC910, 60000);
  memcpy(shadow, &g_ram[0x628], sizeof(shadow));
  rt_sandbox_end();
  if (!ok) { memset(c->ok, 0, sizeof(c->ok)); return false; }
  for (int r = 0; r < ROWS; r++) {
    int nt = r / 30, row = r % 30;
    uint8_t b = shadow[nt * 0x40 + (row >> 2) * 8 + ((wc >> 2) & 7)];
    c->pal[r] = (b >> (((row >> 1) & 1) * 4 + ((wc >> 1) & 1) * 2)) & 3;
  }
  return true;
}

static Col* find(int wc) {
  Col* c = &s_col[wc & (NCOL - 1)];
  return (c->wc == wc && c->key == s_key) ? c : NULL;
}

// does a column on screen come out as the game drew it? (if not: not in a level, or a scene
// this module does not understand; then the sides stay as they are)
static bool self_check(void) {
  Col c;
  int wc = floordiv8(s_cam + 128);
  if (!build(wc, &c)) return false;
  int rows = 0, same = 0;
  for (int r = 0; r < ROWS; r++) {
    if (!c.ok[r]) continue;
    rows++;
    same += g_m.ppu.nt[(r / 30) * 0x400 + (r % 30) * 32 + (wc & 31)] == c.tile[r];
  }
  return rows >= 16 && same * 10 >= rows * 9;  // (doors and other animated parts may differ)
}

static void frame_end(void) {
  if (!s_on || g_m.mirror != MIRROR_HORZ || !g_ppuEnh.ext) { s_valid = false; if (g_wsSideCount) ws_side_clear(); return; }
  // where the status bar starts: the first line below the middle that scrolls differently
  int ref = g_lineScroll[100];
  s_split = 240;
  for (int y = 101; y < 240; y++)
    if (g_lineScroll[y] != ref) { s_split = y; break; }
  s_cam = cam_x();
  int key = area_key();
  if (key != s_key) {
    s_key = key; clear(); s_checkIn = 0;
    s_minX = limit_of(0);
    s_maxX = limit_of(0x7000);
    if (s_minX < 0 || s_maxX < s_minX || s_minX > s_cam || s_maxX < s_cam) { s_minX = s_cam; s_maxX = s_cam; }
  }
  if (--s_checkIn <= 0) { s_valid = self_check(); s_checkIn = s_valid ? 30 : 1; }
  if (!s_valid) { if (g_wsSideCount) ws_side_clear(); return; }
  // the columns the sides need (with a margin for the camera moving), nearest first
  int ext = g_ppuEnh.ext, budget = 24;
  int l0 = floordiv8(s_cam - ext - 16), l1 = floordiv8(s_cam + 47);
  int r0 = floordiv8(s_cam + 208), r1 = floordiv8(s_cam + 256 + ext + 16);
  for (int d = 0; budget > 0 && (l1 - d >= l0 || r0 + d <= r1); d++) {
    int wcs[2] = {l1 - d, r0 + d};
    bool in[2] = {l1 - d >= l0, r0 + d <= r1};
    for (int k = 0; k < 2 && budget > 0; k++) {
      if (!in[k] || find(wcs[k])) continue;
      build(wcs[k], &s_col[wcs[k] & (NCOL - 1)]);
      budget--;
    }
  }
}

// Built columns that are also on screen must match video memory. Run at the first line of every
// frame, after the game's vblank updates, so a scene change (the mission intro, a new area, the
// screen redrawn after a life is lost) blanks the sides on its very first frame instead of showing
// the old level beside the new picture.
static bool still_matches(int wx0) {
  int c0 = floordiv8(wx0) + 4, c1 = floordiv8(wx0) + 28;  // (the edge columns may be mid-update)
  int rows = 0, same = 0;
  for (int wc = c0; wc <= c1; wc++) {
    const Col* c = find(wc);
    if (!c) continue;
    for (int r = 0; r < ROWS; r++) {
      if (!c->ok[r]) continue;
      rows++;
      same += g_m.ppu.nt[(r / 30) * 0x400 + (r % 30) * 32 + (wc & 31)] == c->tile[r];
    }
  }
  return rows < 16 || same * 100 >= rows * 85;  // (doors and other animated parts may differ)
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
    clear();
    ws_side_clear();
    return false;
  }
  return true;
}

static bool tile(int wc, int r, uint8_t* t, uint8_t* pal) {
  if (r < 0 || r >= ROWS) return false;
  if (wc * 8 < s_minX || wc * 8 >= s_maxX + 256) return false;  // outside the level
  const Col* c = find(wc);
  if (!c || !c->ok[r]) return false;
  *t = c->tile[r];
  *pal = c->pal[r];
  return true;
}

static const WsProvider kProvider = {line, tile};

// ------------------------------------------------------------------ sprites and the player
// The world X range on show (the screen plus the sides), when the sides show the level
static bool view_range(int* lo, int* hi) {
  int ext = g_ppuEnh.ext;
  if (!s_on || !s_valid || ext <= 0 || g_m.mirror != MIRROR_HORZ) return false;
  int cam = cam_x();
  *lo = cam - ext;
  *hi = cam + 256 + ext;
  if (*lo < s_minX) *lo = s_minX;
  if (*hi > s_maxX + 256) *hi = s_maxX + 256;
  return true;
}

// FAB1: the game starts drawing its objects (it rebuilds the sprite list at $0200)
void dd1_spr_begin_hook(void) {
  if (!s_on) return;
  if (s_valid) ws_side_begin();
  else ws_side_clear();
}

// FA31: a sprite piece left out because it is off the 256 px screen (or above the playfield).
// $04/$05: its screen X + 4, $06/$07: its height above the ground line (the OAM Y is derived as
// at FA40), X: its OAM slot, whose tile ($0201) and attributes ($0202) are already written.
void dd1_spr_cull_hook(void) {
  if (!s_on || !s_valid || g_ppuEnh.ext <= 0) return;
  if (g_ram[0x07] != 0 || g_ram[0x06] < 0x2B) return;  // vertically out: the game's own rule
  int x = (int16_t)((g_ram[0x05] << 8) | g_ram[0x04]) - 4;
  int ext = g_ppuEnh.ext;
  if (x <= -ext - 8 || x >= 256 + ext) return;
  uint8_t y = (uint8_t)(~(uint8_t)(g_ram[0x06] + 3) - 0x10);
  ws_side_add(x, y, g_ram[0x201 + g_cpu.x], g_ram[0x202 + g_cpu.x]);
}

// B701 (one player): keeps player 1 inside screen X $18..$E7. With the sides on, the same margin
// applies to the wider view (and to the level's ends). Returns B72F (its RTS) when done here.
static bool p1_range(int* lo, int* hi) {
  int vlo, vhi;
  if (g_ram[0x32] != 0 || !view_range(&vlo, &vhi)) return false;
  *lo = vlo + 0x18;
  *hi = vhi - 0x19;
  return *lo <= *hi;
}

int dd1_p1_clamp_hook(void) {
  int lo, hi;
  if (!p1_range(&lo, &hi)) return -1;
  int x = (g_ram[0x62] << 8) | g_ram[0x5A];
  if (x < lo) x = lo;
  if (x > hi) x = hi;
  g_ram[0x5A] = (uint8_t)x;
  g_ram[0x62] = (uint8_t)(x >> 8);
  return 0xB72F;
}

// A8E0 (X = 0: player 1): carry set when player 1 is within 32 px of the screen's edge
int dd1_p1_edge_hook(void) {
  int lo, hi;
  if (g_cpu.x != 0 || !p1_range(&lo, &hi)) return -1;
  int x = (g_ram[0x62] << 8) | g_ram[0x5A];
  return (x < lo + 8 || x > hi - 8) ? 0xA901 : 0xA903;  // SEC; RTS / CLC; RTS
}

// the status bar marker: sprite 0 (tile FF, behind the background) and the black block over it
// (slot 1, tile FE), both at the right edge just above the status bar, which a TV crops away
static bool hide_sprite(int slot, const uint8_t* s) {
  return slot < 2 && s[1] >= 0xFE && s[3] >= 0xF0 - 16 && s[0] >= 0xB0;
}

void dd1_wide_attach(bool on) {
  if (!on && g_wsProvider != &kProvider) { s_on = false; return; }  // another game's module owns the hooks
  s_on = on;
  s_valid = false;
  s_key = INT_MIN;
  clear();
  g_wsProvider = on ? &kProvider : NULL;
  g_rtFrameHook = on ? frame_end : NULL;
  g_ppuEnh.hideSprite = on ? hide_sprite : NULL;
}

// after a state load or rewind step: the camera may have jumped, so take it again and check the
// level now (the next frame is drawn before frame_end would). Built columns stay valid: they are
// kept per area and world column.
void dd1_wide_reset(void) {
  if (!s_on) return;
  s_checkIn = 0;
  frame_end();
}

// test helper (dd_coretest): build one world column now
bool dd1_wide_debug_build(int wc, uint8_t* tiles, uint8_t* ok) {
  Col c;
  s_key = area_key();
  bool r = build(wc, &c);
  memcpy(tiles, c.tile, ROWS);
  memcpy(ok, c.ok, ROWS);
  return r;
}

// test helper: what the game's camera limit routine (CD1B) does to a far-out camera X
int dd1_wide_debug_limit(int camX) {
  rt_sandbox_begin();
  g_ram[0xDB] = (uint8_t)camX; g_ram[0xDC] = (uint8_t)(camX >> 8);
  g_ram[0xDF] = (uint8_t)camX; g_ram[0xE0] = (uint8_t)(camX >> 8);
  bool ok = rt_sandbox_call(0xCD1B, 20000);
  int r = (g_ram[0xDC] << 8) | g_ram[0xDB];
  rt_sandbox_end();
  return ok ? r : -99999;
}
