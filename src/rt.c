// Runtime core: memory-mapped I/O, hardware sync, interrupts, the block dispatcher with its
// interpreter fallback, logging of entry points the static recompiler missed, save states.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rt.h"
#include "nes.h"
#include "widescreen.h"

Cpu6502 g_cpu;
uint8_t g_ram[0x800];
uint8_t g_prgram[0x2000];
int32_t g_cyc, g_evt;
uint8_t g_mapChanged, g_cpuJammed;
Machine g_m;
uint8_t g_padState[2];
int g_overclockLines;
RtStats g_rtStats;
uint32_t* g_pcHist;  // debug: dispatches per address (coretest)
void (*g_dbgStep)(uint16_t pc);  // debug: called before every dispatch (coretest)
bool g_rtForceInterp;
void (*g_rtFrameHook)(void);
static bool s_sandbox;  // running a game routine on a scratch copy of the machine (rt_sandbox_*)

// ------------------------------------------------------------------ hardware sync
static void update_evt(void) {
  if (g_m.ppu.nmiPending || (!C.i && (g_m.mmc3.irqPending || g_m.apu.fIrq || g_m.apu.dIrq))) { g_evt = 0; return; }
  if (g_m.ocBudget > 0) { g_evt = g_m.ocBudget; return; }
  int d = ppu_dots_to_event();
  g_evt = (d + 2) / 3;
  if (g_evt < 1) g_evt = 1;
}

static void hw_flush(void) {
  int n = g_cyc;
  g_cyc = 0;
  if (n > 0) g_m.cpuCycles += (uint64_t)n;  // (the MMC1 uses this to spot back-to-back writes)
  if (s_sandbox) return;  // the hardware stands still
  if (g_m.ocBudget > 0) {
    // overclock: extra CPU time while the PPU and APU stand still in vblank
    int take = n < g_m.ocBudget ? n : g_m.ocBudget;
    g_m.ocBudget -= take;
    n -= take;
  }
  if (n > 0) {
    uint32_t frame = g_m.ppu.frame;
    apu_run(n);
    ppu_run(n * 3);
    if (g_m.ppu.frame != frame && g_overclockLines > 0) {
      g_m.ocBudget = g_overclockLines * 341 / 3;
      // The extra time is spent at the start of vblank, but the sprite-0 hit / overflow flags of the
      // frame just drawn only clear on the pre-render line. A game that finishes its frame early and
      // then waits for sprite 0 (Double Dragon's status bar split) would see the stale flag and split
      // at the top of the screen. On original timing it never polls that early, so clear them now.
      g_m.ppu.status &= 0x9f;
    }
  }
  update_evt();
}

uint8_t io_read(uint16_t a) {
  hw_flush();
  if (s_sandbox) return 0;  // no side effects (status flags, pad shift)
  if (a < 0x4000) return ppu_read_reg(a);
  if (a == 0x4015) { uint8_t r = apu_read_status(); update_evt(); return r; }
  if (a == 0x4016 || a == 0x4017) {
    int i = a & 1;
    uint8_t r;
    if (g_m.padStrobe) r = g_padState[i] & 1;
    else { r = g_m.padShift[i] & 1; g_m.padShift[i] = (uint8_t)((g_m.padShift[i] >> 1) | 0x80); }
    return 0x40 | r;
  }
  return 0;
}

void (*g_dbgIoWrite)(uint16_t a, uint8_t v);  // debugging: sees every I/O write
void io_write(uint16_t a, uint8_t v) {
  hw_flush();
  if (g_dbgIoWrite) g_dbgIoWrite(a, v);
  if (s_sandbox) { if (a >= 0x8000) mapper_write(a, v); return; }  // only bank switching
  if (a < 0x4000) { ppu_write_reg(a, v); update_evt(); return; }
  if (a >= 0x8000) { mapper_write(a, v); update_evt(); return; }
  if (a == 0x4014) {
    // OAM DMA: 513 cycles (514 on odd cycles), copied at once
    uint16_t base = (uint16_t)(v << 8);
    for (int i = 0; i < 256; i++) g_m.ppu.oam[(g_m.ppu.oamaddr + i) & 0xff] = RD((uint16_t)(base + i));
    g_cyc += 513 + (g_m.apu.cycle & 1);
    ws_spr_dma();
    return;
  }
  if (a == 0x4016) {
    bool old = g_m.padStrobe;
    g_m.padStrobe = v & 1;
    if (old && !g_m.padStrobe) { g_m.padShift[0] = g_padState[0]; g_m.padShift[1] = g_padState[1]; }
    return;
  }
  if (a < 0x4018) { apu_write(a, v); update_evt(); return; }
}

// ------------------------------------------------------------------ block lookup
static uint32_t* s_keys;
static BlockFn* s_fns;
static uint32_t s_mask;
static int s_lagAddr = -1;

static void table_build(const RecompEntry* table, int count) {
  free(s_keys);
  free(s_fns);
  uint32_t size = 1;
  while (size < (uint32_t)count * 2u + 2) size <<= 1;
  s_keys = calloc(size, sizeof(uint32_t));
  s_fns = calloc(size, sizeof(BlockFn));
  s_mask = size - 1;
  for (int i = 0; i < count; i++) {
    if (!table[i].fn) continue;
    uint32_t k = table[i].key, h = (k * 0x9E3779B1u) & s_mask;
    while (s_keys[h]) h = (h + 1) & s_mask;
    s_keys[h] = k + 1;
    s_fns[h] = table[i].fn;
  }
}

static inline BlockFn table_find(uint32_t key) {
  uint32_t h = (key * 0x9E3779B1u) & s_mask;
  for (;;) {
    uint32_t k = s_keys[h];
    if (k == key + 1) return s_fns[h];
    if (!k) return NULL;
    h = (h + 1) & s_mask;
  }
}

// ------------------------------------------------------------------ discovered entries
static uint32_t* s_seen;
static const uint32_t s_seenMask = (1u << 16) - 1;
static uint32_t s_pending[4096];
static int s_npending;
static char s_entriesPath[1024];

void rt_set_entries_path(const char* path) { snprintf(s_entriesPath, sizeof(s_entriesPath), "%s", path); }

void rt_flush_entries(void) {
  if (!s_npending || !s_entriesPath[0]) { s_npending = 0; return; }
  FILE* f = fopen(s_entriesPath, "a");
  if (f) {
    for (int i = 0; i < s_npending; i++) fprintf(f, "%02X %04X\n", s_pending[i] >> 16, s_pending[i] & 0xffff);
    fclose(f);
  }
  s_npending = 0;
}

static void note_miss(uint32_t key) {
  uint32_t h = (key * 0x85EBCA6Bu) & s_seenMask;
  while (s_seen[h]) {
    if (s_seen[h] == key + 1) return;
    h = (h + 1) & s_seenMask;
  }
  if (g_rtStats.newEntries >= (int)(s_seenMask / 2)) return;
  s_seen[h] = key + 1;
  g_rtStats.newEntries++;
  s_pending[s_npending++] = key;
  if (s_npending == (int)(sizeof(s_pending) / sizeof(s_pending[0]))) rt_flush_entries();
}

// ------------------------------------------------------------------ execution
static bool s_logNext = true;
static uint32_t s_irqCount;

static void interrupt(uint16_t vec) {
  PUSH((uint8_t)(C.pc >> 8));
  PUSH((uint8_t)C.pc);
  PUSH(GETP() & ~0x10);
  C.i = 1;
  C.pc = (uint16_t)(RD(vec) | RD((uint16_t)(vec + 1)) << 8);
  g_cyc += 7;
}

static inline void rt_step(void) {
  if (g_m.ppu.nmiPending) {
    g_m.ppu.nmiPending = 0;
    if (s_lagAddr >= 0 && g_ram[s_lagAddr]) g_rtStats.lagFrames++;  // the game's "frame logic busy" flag
    interrupt(0xfffa);
    s_logNext = true;
    hw_flush();
    return;
  }
  if (!C.i && (g_m.mmc3.irqPending || g_m.apu.fIrq || g_m.apu.dIrq)) {
    s_irqCount++;
    interrupt(0xfffe);
    s_logNext = true;
    hw_flush();
    return;
  }
  if (g_cpuJammed) { g_cyc += 2; hw_flush(); return; }
  uint16_t pc = C.pc;
  if (g_pcHist) g_pcHist[pc]++;
  if (g_dbgStep) g_dbgStep(pc);
  if (pc >= 0x8000 && !g_rtForceInterp) {
    uint32_t key = ((uint32_t)g_prgBank[(pc >> 13) & 3] << 16) | pc;
    BlockFn f = table_find(key);
    if (f) {
      g_mapChanged = 0;
      f();
      hw_flush();
      g_rtStats.frameBlocks++;
      s_logNext = true;
      return;
    }
    if (s_logNext) note_miss(key);
  }
  interp_step();
  g_rtStats.frameInterp++;
  uint16_t after = C.pc;
  s_logNext = after < pc || after > pc + 3;
  if (g_cyc >= g_evt) hw_flush();
}

void rt_run_frame(void) {
  g_rtStats.frameBlocks = g_rtStats.frameInterp = 0;
  s_irqCount = 0;
  g_frameDone = false;
  long guard = 0;
  while (!g_frameDone && guard++ < 2000000) rt_step();
  g_rtStats.frameIrqs = s_irqCount;
  g_rtStats.blocks += g_rtStats.frameBlocks;
  g_rtStats.interp += g_rtStats.frameInterp;
  if (g_rtFrameHook) g_rtFrameHook();
}

// ------------------------------------------------------------------ sandbox
// Lets a game module call one of the game's own routines (to have it work something out, e.g. the
// level beside the screen) without that affecting the real game: the whole machine is saved first
// and put back afterwards, and meanwhile the PPU / APU stand still and ignore writes (mapper writes,
// i.e. bank switching, still happen, so the routine sees the banks it expects).
static Machine s_sbM;
static Cpu6502 s_sbCpu;
static uint8_t s_sbRam[0x800], s_sbPrgram[0x2000];
static int32_t s_sbCyc, s_sbEvt;
static uint8_t s_sbMapChanged, s_sbJammed;

void rt_sandbox_begin(void) {
  s_sbM = g_m;
  s_sbCpu = g_cpu;
  memcpy(s_sbRam, g_ram, sizeof(g_ram));
  memcpy(s_sbPrgram, g_prgram, sizeof(g_prgram));
  s_sbCyc = g_cyc; s_sbEvt = g_evt; s_sbMapChanged = g_mapChanged; s_sbJammed = g_cpuJammed;
  g_cyc = 0;
  s_sandbox = true;
}

// JSR addr and run until it returns (false: it did not within maxSteps instructions)
bool rt_sandbox_call(uint16_t addr, int maxSteps) {
  const uint16_t ret = 0x0001;  // returns to this address: never part of the game's code
  g_ram[0x100 | C.s] = (uint8_t)((ret - 1) >> 8); C.s--;
  g_ram[0x100 | C.s] = (uint8_t)(ret - 1); C.s--;
  C.pc = addr;
  g_cpuJammed = 0;
  for (int i = 0; i < maxSteps; i++) {
    if (C.pc == ret) return true;
    if (g_cpuJammed) return false;
    interp_step();
    g_cyc = 0;
  }
  return false;
}

void rt_sandbox_end(void) {
  g_m = s_sbM;
  g_cpu = s_sbCpu;
  memcpy(g_ram, s_sbRam, sizeof(g_ram));
  memcpy(g_prgram, s_sbPrgram, sizeof(g_prgram));
  g_cyc = s_sbCyc; g_evt = s_sbEvt; g_mapChanged = s_sbMapChanged; g_cpuJammed = s_sbJammed;
  s_sandbox = false;
  mapper_update_maps();
}

static void power_on(bool hard) {
  if (hard) {
    memset(g_ram, 0, sizeof(g_ram));
    memset(g_prgram, 0, sizeof(g_prgram));
    ppu_reset();
  }
  apu_reset();
  mapper_reset();
  ws_reset();
  memset(&C, 0, sizeof(C));
  C.s = 0xfd;
  C.i = 1;
  C.pc = (uint16_t)(RD(0xfffc) | RD(0xfffd) << 8);
  g_cyc = 0;
  g_cpuJammed = 0;
  g_m.ocBudget = 0;
  g_m.padStrobe = 0;
  update_evt();
}

bool rt_init(const uint8_t* rom, int size, const RecompEntry* table, int count, int lagAddr) {
  rt_flush_entries();
  if (!cart_load(rom, size)) return false;
  table_build(table, count);
  s_lagAddr = lagAddr;
  if (!s_seen) s_seen = calloc(s_seenMask + 1, sizeof(uint32_t));
  else memset(s_seen, 0, (s_seenMask + 1) * sizeof(uint32_t));
  memset(&g_rtStats, 0, sizeof(g_rtStats));
  ppu_build_palette();
  power_on(true);
  return true;
}

void rt_reset(void) { power_on(true); }

// ------------------------------------------------------------------ save states
#define STATE_MAGIC 0x31534444u  // "DDS1"
#define STATE_VERSION 1
#define STATE_CORE ((int)(sizeof(g_m) + sizeof(g_cpu) + sizeof(g_ram) + sizeof(g_prgram) + 1))

int rt_save_state(uint8_t** out) {
  hw_flush();
  g_m.magic = STATE_MAGIC;
  g_m.version = STATE_VERSION;
  int size = STATE_CORE + ws_state_size();
  uint8_t* d = malloc(size);
  uint8_t* p = d;
  memcpy(p, &g_m, sizeof(g_m)); p += sizeof(g_m);
  memcpy(p, &g_cpu, sizeof(g_cpu)); p += sizeof(g_cpu);
  memcpy(p, g_ram, sizeof(g_ram)); p += sizeof(g_ram);
  memcpy(p, g_prgram, sizeof(g_prgram)); p += sizeof(g_prgram);
  *p++ = g_cpuJammed;
  ws_state_save(p);
  *out = d;
  return size;
}

bool rt_load_state(const uint8_t* d, int size) {
  if (size < (int)sizeof(Machine)) return false;
  const Machine* m = (const Machine*)d;
  if (m->magic != STATE_MAGIC) return false;
  if (m->version != STATE_VERSION || size != STATE_CORE + ws_state_size()) return false;
  const uint8_t* p = d;
  memcpy(&g_m, p, sizeof(g_m)); p += sizeof(g_m);
  memcpy(&g_cpu, p, sizeof(g_cpu)); p += sizeof(g_cpu);
  memcpy(g_ram, p, sizeof(g_ram)); p += sizeof(g_ram);
  memcpy(g_prgram, p, sizeof(g_prgram)); p += sizeof(g_prgram);
  g_cpuJammed = *p++;
  g_cyc = 0;
  mapper_update_maps();
  ws_state_load(p);
  update_evt();
  return true;
}
