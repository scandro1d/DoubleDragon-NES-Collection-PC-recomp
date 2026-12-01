#include <string.h>
#include <limits.h>
#include "nes.h"
#include "widescreen.h"
#include "cpu_rt.h"

const WsProvider* g_wsProvider;
int g_wsRefLine = 168;  // a playfield line (outside the game's status area), set per game
#define REF_LINE g_wsRefLine

// everything here is part of save states (and so of rewind), see ws_state_save / ws_state_load
typedef struct WsState {
  // nametable column tracking
  int tag[64];      // world column each nametable ring column holds (INT_MIN = unknown)
  int world;        // world X of the reference line's left edge
  int refScroll;    // that line's scroll position (0..511) in the last frame (-1 = none)
  int capScroll;    // captured this frame
  int assume;       // after loading an old state: trust whatever the nametables hold
  // side sprites, being built / last finished
  WsSprite build[WS_MAX_SIDE_SPR], ready[WS_MAX_SIDE_SPR];
  int nbuild, nready;
  // sprite draw order, being built / last finished
  uint16_t keyBuild[64], keyReady[64];
  int lastObj, seq;
  // what the PPU uses this frame
  WsSprite side[WS_MAX_SIDE_SPR];
  int sideCount;
  uint16_t key[64];
} WsState;
static WsState W;
static bool s_sideBuilding;  // a side sprite list was started since the last OAM DMA
static uint8_t s_seq[64];  // the last frame's visible tiles in writing order
static int s_seqN, s_down;
static int s_revKnown, s_rev;  // the game said whether this frame's list is reversed

WsSprite g_wsSide[WS_MAX_SIDE_SPR];
int g_wsSideCount;
bool g_wsNoSide;
bool g_wsNoOrder;  // test switch: plain hardware order

// stable sprite priority: the game rotates OAM slots every frame, so overlapping sprites swap
// which one is on top. Each slot the sprite writer fills gets a key (object slot, piece number)
// so that, with flicker removal on, the PPU can draw overlaps in the same order every frame.
uint16_t g_sprKey[64];
int g_sprOrderDir = 0;  // 0: earlier pieces of an object on top (as the game shows most frames), 1: later

static void publish(void) {
  memcpy(g_wsSide, W.side, sizeof(WsSprite) * W.sideCount);
  g_wsSideCount = g_wsNoSide ? 0 : W.sideCount;
  memcpy(g_sprKey, W.key, sizeof(g_sprKey));
}

int ws_state_size(void) { return (int)sizeof(WsState); }
void ws_state_save(uint8_t* out) { memcpy(out, &W, sizeof(W)); }
void ws_state_load(const uint8_t* in) { memcpy(&W, in, sizeof(W)); publish(); }

void ws_assume_loaded(void) { ws_reset(); W.assume = 1; }

void ws_reset(void) {
  memset(&W, 0, sizeof(W));
  s_seqN = 0;
  s_down = 0;
  s_revKnown = s_rev = 0;
  s_sideBuilding = false;
  for (int i = 0; i < 64; i++) {
    W.tag[i] = INT_MIN;
    W.keyBuild[i] = W.keyReady[i] = W.key[i] = 0xffff;
  }
  W.refScroll = W.capScroll = -1;
  W.lastObj = -1;
  publish();
}

void ws_side_begin(void) { W.nbuild = 0; s_sideBuilding = true; }
void ws_side_clear(void) {
  W.nbuild = W.nready = W.sideCount = 0;
  s_sideBuilding = false;
  publish();
}
void ws_side_add(int x, int y, int tile, int attr) {
  if (W.nbuild < WS_MAX_SIDE_SPR) W.build[W.nbuild++] = (WsSprite){(int16_t)x, (uint8_t)y, (uint8_t)tile, (uint8_t)attr};
}

// Stable sprite order. Some games write the same list of sprite pieces into OAM upward from slot
// 0 on one frame and downward from slot 63 on the next (Double Dragon II and III), so that with
// more than 8 sprites on a line a different part drops out each frame. The NES puts lower slots in
// front, so wherever two characters overlap, the one in front swaps every frame. With the sprite
// limit removed nothing drops out, and keys in the game's own writing order (the direction whose
// visible tiles best continue the last frame's sequence) keep the overlaps steady. A game module
// that knows when the list is reversed says so instead (ws_spr_reversed), which never guesses wrong.
static int seq_match(const uint8_t* t, int n) {
  int m = 0;
  for (int k = 0; k < n && k < s_seqN; k++) m += t[k] == s_seq[k];
  return m;
}
void ws_spr_reversed(bool reversed) { s_revKnown = 1; s_rev = reversed; }

static void order_keys(void) {
  const uint8_t* oam = g_m.ppu.oam;
  uint8_t up[64], dn[64];
  int n = 0;
  for (int i = 0; i < 64; i++) if (oam[i * 4] < 0xEF) up[n++] = oam[i * 4 + 1];
  for (int k = 0; k < n; k++) dn[k] = up[n - 1 - k];
  int mu = seq_match(up, n), md = seq_match(dn, n);
  if (s_revKnown) s_down = s_rev;
  else if (mu != md) s_down = md > mu;  // a tie (nothing to go by): keep the last direction
  memcpy(s_seq, s_down ? dn : up, n);
  s_seqN = n;
  for (int i = 0; i < 64; i++) W.key[i] = (uint16_t)(s_down && !g_wsNoOrder ? 63 - i : i);
}

// OAM DMA: the last finished lists become what the PPU shows
void ws_spr_dma(void) {
  if (s_sideBuilding) {
    memcpy(W.ready, W.build, sizeof(WsSprite) * W.nbuild);
    W.nready = W.nbuild;
    s_sideBuilding = false;
  }
  memcpy(W.side, W.ready, sizeof(WsSprite) * W.nready);
  W.sideCount = W.nready;
  order_keys();
  publish();
}

// ------------------------------------------------------------------ nametable columns
static int floordiv8(int v) { return v >= 0 ? v >> 3 : -((-v + 7) >> 3); }

void ws_note_nt_write(uint16_t a) {
  if (g_m.mirror != MIRROR_VERT) return;  // only 256 px across: nothing to extend
  int row = (a >> 5) & 31;
  if (row >= 30) return;        // attribute table
  int rc = (((a >> 10) & 1) << 5) | (a & 31);
  int center = floordiv8(W.world + 128);
  // the world column congruent to rc (mod 64) nearest the middle of the screen
  int base = center - 32;
  W.tag[rc] = base + ((rc - base) % 64 + 64) % 64;
}

void ws_line_begin(int y, int scrollX, int ntBase, int coarseY, int ext, uint8_t* valid) {
  (void)ntBase; (void)coarseY;
  if (y == REF_LINE) W.capScroll = scrollX;
  if (!ext) return;
  bool ok = g_m.mirror == MIRROR_VERT && W.refScroll >= 0;
  int lineWorld = W.world;
  if (ok) {
    int d = ((scrollX - W.refScroll) % 512 + 512 + 256) % 512 - 256;
    lineWorld += d;
  }
  for (int px = -ext; px < 256 + ext; px++) {
    if (px == 8) px = 256;  // 0..7: the column the game normally hides
    if (px >= 256 + ext) break;
    if (!ok) { valid[px] = 0; continue; }
    int rc = ((scrollX + px) & 511) >> 3;
    valid[px] = W.tag[rc] == floordiv8(lineWorld + px);
  }
}

void ws_frame_end(void) {
  if (W.capScroll >= 0) {
    if (W.refScroll >= 0) {
      int d = ((W.capScroll - W.refScroll) % 512 + 512 + 256) % 512 - 256;
      W.world += d;
    } else {
      W.world = W.capScroll;
      if (W.assume) {
        int center = floordiv8(W.world + 128), base = center - 32;
        for (int rc = 0; rc < 64; rc++) W.tag[rc] = base + ((rc - base) % 64 + 64) % 64;
        W.assume = 0;
      }
    }
    W.refScroll = W.capScroll;
  }
  W.capScroll = -1;
}

#include <stdio.h>
void ws_debug(FILE* f) {
  fprintf(f, "world=%d ref=%d tags:", W.world, W.refScroll);
  for (int i = 0; i < 64; i++) fprintf(f, " %d", W.tag[i] == INT_MIN ? -9999 : W.tag[i]);
  fprintf(f, "\n");
}
