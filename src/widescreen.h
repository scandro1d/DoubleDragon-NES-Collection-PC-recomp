// Widescreen support: decides which nametable columns outside the original 256 px view hold
// the right part of the level. Every nametable tile write is tagged with the level ("world")
// column it belongs to; a side column is drawn only when its tag matches the column the
// wider view expects there. Columns the game has not loaded yet are left as backdrop.
#pragma once
#include <stdint.h>
#include <stdbool.h>
void ws_reset(void);
void ws_assume_loaded(void);  // after loading a state that has no widescreen data (old version)
void ws_note_nt_write(uint16_t addr);
void ws_line_begin(int y, int scrollX, int ntBase, int coarseY, int ext, uint8_t* valid);
void ws_frame_end(void);
extern int g_wsRefLine;  // a screen line in the scrolling playfield (per game)

// For games that keep no level beside the screen (horizontal mirroring), a game module can supply
// it (dd1_wide.c). line: is screen line y part of the scrolling playfield, and if so the world X
// of its pixel 0. tile: the tile and palette (0..3) at world tile column wc, nametable row r
// (0..29 the upper nametables, 30..59 the lower ones); false if not known.
typedef struct WsProvider {
  bool (*line)(int y, int scrollX, int* worldX);
  bool (*tile)(int wc, int r, uint8_t* tile, uint8_t* pal);
} WsProvider;
extern const WsProvider* g_wsProvider;

// Sprites drawn in the side areas, filled by per-game sprite hooks (Double Dragon: dd1_wide.c):
// ws_side_begin when the game starts building its sprite list, ws_side_add for each piece it
// leaves out for being past the screen edge. The next OAM DMA shows the finished list.
typedef struct WsSprite { int16_t x; uint8_t y, tile, attr; } WsSprite;
#define WS_MAX_SIDE_SPR 128
extern WsSprite g_wsSide[WS_MAX_SIDE_SPR];  // shown this frame
extern int g_wsSideCount;
extern bool g_wsNoSide;  // test switch: never show side sprites
extern bool g_wsNoOrder;  // test switch: no stable sprite order
void ws_spr_dma(void);
void ws_side_begin(void);
void ws_side_clear(void);  // no side sprites (the sides don't show the level)
void ws_side_add(int x, int y, int tile, int attr);
// the game has started its sprite list (false) / reversed the finished list (true), for the
// stable sprite order; games that never call it get their direction guessed
void ws_spr_reversed(bool reversed);
extern uint16_t g_sprKey[64];  // per OAM slot: draw-order key (lower = on top), 0xffff = unknown
extern int g_sprOrderDir;  // OAM DMA: the last finished list becomes visible

// widescreen / sprite-order tracking saved with each save state (and rewind step)
int ws_state_size(void);
void ws_state_save(uint8_t* out);
void ws_state_load(const uint8_t* in);
