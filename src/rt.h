// Recompiled-game runtime: owns the emulated NES hardware and runs recompiled blocks.
#pragma once
#include <stdint.h>
#include <stdbool.h>

typedef struct RtStats {
  uint64_t blocks, interp;            // totals
  uint32_t frameBlocks, frameInterp;  // last frame
  int newEntries;                     // entry points discovered this session
  uint32_t frameIrqs;                 // IRQs taken last frame
  long lagFrames;                     // NMIs that found the game still busy with the last frame (slowdown)
} RtStats;

extern RtStats g_rtStats;
extern bool g_rtForceInterp;  // debug: interpreter only
extern uint32_t* g_pcHist;    // debug: when set, counts dispatches per address

#include "cpu_rt.h"
// load a game: its ROM, its recompiled blocks, and the RAM flag that is set while its frame
// logic runs (for counting lag frames, -1 = none)
bool rt_init(const uint8_t* rom, int size, const RecompEntry* table, int count, int lagAddr);
void rt_reset(void);
void rt_run_frame(void);                     // runs until the next vblank starts
void rt_set_entries_path(const char* path);  // where discovered entry points are appended
void rt_flush_entries(void);
int rt_save_state(uint8_t** out);            // returns size, *out malloc'd
bool rt_load_state(const uint8_t* data, int size);

extern void (*g_rtFrameHook)(void);          // called after every rt_run_frame (game modules)
// run game routines on a scratch copy of the machine: begin, any number of calls (set up RAM /
// registers in between, read the results after), end puts everything back as it was
void rt_sandbox_begin(void);
bool rt_sandbox_call(uint16_t addr, int maxSteps);
void rt_sandbox_end(void);
