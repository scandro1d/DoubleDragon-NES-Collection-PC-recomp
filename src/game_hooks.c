// Small fixes to the games, called from their recompiled code (see HOOKS in tools/recomp.py).
#include "cpu_rt.h"

// Double Dragon: the mode menu (MODE A/B, 1/2 PLAYER) moves its cursor only on Select; its loop at
// E2C6 reads the pad (FD3D) and then tests $F7 & $F5 & $20 (held and newly pressed Select). Called
// right after the pad read: a new Down press counts as Select (cursor down), a new Up press steps the
// cursor ($0527, 0..3) back two first so the game's +1 lands one entry up. Pad bits: A=80 B=40
// Select=20 Start=10 Up=08 Down=04 Left=02 Right=01; $F5 = new presses, $F7 = held.
void dd1_mode_menu_hook(void) {
  uint8_t fresh = g_ram[0xF5];
  if (!(fresh & 0x0C) || (fresh & 0x20)) return;
  if (fresh & 0x08) g_ram[0x527] = (uint8_t)((g_ram[0x527] + 2) & 3);
  g_ram[0xF5] |= 0x20;
  g_ram[0xF7] |= 0x20;
}
