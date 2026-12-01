#include "games.h"

#define GAME_TABLE(p) \
  extern const RecompEntry p##_recomp_table[]; \
  extern const int p##_recomp_count; \
  extern const char p##_recomp_rom_sha1[];
GAME_TABLE(dd1)
GAME_TABLE(dd2)
GAME_TABLE(dd3)

int g_curGame = -1;

// Double Dragon, II and III use horizontal mirroring: only one screen of level is ever in video
// memory, so there is nothing to show beside it. For Double Dragon dd1_wide.c has the game build
// the columns beside the screen; for II and III dd23_wide.c reads them from the level data in ROM.
const GameInfo g_games[GAME_COUNT] = {
  {"dd1", "Double Dragon", "Double Dragon (USA).nes", "double dragon 1.png",
   dd1_recomp_rom_sha1, dd1_recomp_table, &dd1_recomp_count, -1, 160, 1},
  {"dd2", "Double Dragon II: The Revenge", "Double Dragon II - The Revenge (USA).nes", "double dragon 2.png",
   dd2_recomp_rom_sha1, dd2_recomp_table, &dd2_recomp_count, -1, 160, 1},
  {"dd3", "Double Dragon III: The Sacred Stones", "Double Dragon III - The Sacred Stones (USA).nes", "double dragon iii.png",
   dd3_recomp_rom_sha1, dd3_recomp_table, &dd3_recomp_count, -1, 160, 1},
};
