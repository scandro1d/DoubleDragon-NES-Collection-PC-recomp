// The three games of the collection: names, files, and the recompiled code of each.
#pragma once
#include "cpu_rt.h"

#define GAME_COUNT 3

typedef struct GameInfo {
  const char* id;            // file prefix: dd1.state, entries_found_dd1.txt, ...
  const char* title;         // shown under the art in the game selection
  const char* romFile;       // the ROM's usual file name (looked for next to the exe)
  const char* artFile;       // box art next to the exe
  const char* sha1;          // SHA-1 of the ROM this build was made from ("" = not built)
  const RecompEntry* table;  // recompiled blocks
  const int* count;
  int lagAddr;               // RAM flag set while the game's frame logic runs (-1 = unknown)
  int wsRefLine;             // a screen line inside the scrolling playfield (16:9 extended view)
  int wsExtend;              // 1: the game keeps level graphics beside the screen (vertical mirroring),
                             // so 16:9 extended view has real content; 0: it uses the fallback instead
} GameInfo;

extern const GameInfo g_games[GAME_COUNT];
extern int g_curGame;  // game running (0..2), -1 = game selection screen
