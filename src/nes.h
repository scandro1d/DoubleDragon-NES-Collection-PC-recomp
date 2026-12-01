// NES hardware state: PPU, APU, MMC1 / MMC3 mapper and controllers. Everything that is saved in a
// save state lives in one plain struct (no pointers), so states are a straight copy.
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "cpu_rt.h"

#define PPU_MAX_EXT 112                 // widescreen: extra pixels per side
#define PPU_FB_W (256 + 2 * PPU_MAX_EXT)
#define PPU_FB_H 240

typedef struct Ppu {
  uint8_t ctrl, mask, status, oamaddr, buf, openbus;
  uint8_t x, w;
  uint16_t v, t;
  int line, dot;          // line 0-239 visible, 240 post, 241-260 vblank, 261 pre-render
  uint8_t odd;
  uint8_t nmiPending;
  int s0dot;              // dot where sprite 0 hits on the current line, -1 = none
  uint32_t frame;
  uint8_t oam[256];
  uint8_t nt[0x800];
  uint8_t pal[32];
  uint8_t chrram[0x2000];
} Ppu;

typedef struct Pulse {
  uint8_t enabled, duty, halt, constVol, vol, seq;
  uint8_t envStart, envDiv, envVol;
  uint8_t swEn, swPeriod, swNeg, swShift, swDiv, swReload;
  uint16_t timer, period;
  uint8_t len;
} Pulse;

typedef struct Apu {
  Pulse p[2];
  // triangle
  uint8_t tEn, tHalt, tLinReload, tLin, tLinFlag, tSeq, tLen;
  uint16_t tTimer, tPeriod;
  // noise
  uint8_t nEn, nHalt, nConst, nVol, nMode, nEnvStart, nEnvDiv, nEnvVol, nLen;
  uint16_t nTimer, nPeriod, nShift;
  // DMC
  uint8_t dEn, dIrqEn, dLoop, dOut, dBuf, dBufFull, dShift, dBits, dSilent, dIrq;
  uint16_t dRate, dTimer, dAddr, dLen, dCurAddr, dRemain;
  // frame counter
  uint8_t fMode, fInhibit, fIrq;
  int32_t fCycle;
  int32_t fResetDelay;
  uint32_t cycle;
  // output
  double sampleAcc, sampleSum;
  int sampleCnt;
  float hp1x, hp1y, hp2x, hp2y, lp;
} Apu;

typedef struct Mmc3 {
  uint8_t sel, r[8], mirror, ramProt;
  uint8_t irqLatch, irqCounter, irqReload, irqEnabled, irqPending;
} Mmc3;

typedef struct Mmc1 {
  uint8_t shift, count, ctrl, chr0, chr1, prg;
  uint64_t lastWrite;     // CPU cycle of the last write (writes on consecutive cycles are ignored)
} Mmc1;

// nametable mirroring
enum { MIRROR_VERT, MIRROR_HORZ, MIRROR_ONE_A, MIRROR_ONE_B };

typedef struct Machine {
  uint32_t magic, version;   // CPU registers, RAM and PRG-RAM are saved next to this struct
  Ppu ppu;
  Apu apu;
  Mmc3 mmc3;
  Mmc1 mmc1;
  uint8_t mirror;         // MIRROR_*
  uint64_t cpuCycles;     // CPU cycles run since power-on
  uint8_t padStrobe, padShift[2];
  int32_t ocBudget;       // overclock: CPU cycles left to run while the PPU waits in vblank
} Machine;

extern Machine g_m;
extern uint32_t g_fb[PPU_FB_H * PPU_FB_W];  // XRGB8888, game pixel (0,0) at column PPU_MAX_EXT
// smooth scrolling: the background alone, which pixels a sprite covers, and each line's
// horizontal scroll position (0..511, -1 = rendering off)
extern uint32_t g_fbBg[PPU_FB_H * PPU_FB_W];
extern uint8_t g_sprMask[PPU_FB_H * PPU_FB_W];
extern int16_t g_lineScroll[PPU_FB_H];
extern int16_t g_lineScrollY[PPU_FB_H];  // per line: vertical position in the nametable pair (0..479), -1 = no background
extern uint8_t g_padState[2];              // NES button bits: A B Select Start Up Down Left Right
extern const uint8_t* g_chrmap[8];          // 1 KB CHR windows

// enhancements (set by the frontend every frame)
typedef struct PpuEnh {
  int ext;              // extra pixels per side to render (0 = 4:3)
  bool noSpriteLimit;   // draw all sprites on a line (no flicker / dropout)
  // a game's helper sprites that a TV hides at the picture's edge (Double Dragon's status bar
  // marker): not drawn, but sprite 0 still splits the screen as before
  bool (*hideSprite)(int slot, const uint8_t* oam4);
} PpuEnh;
extern PpuEnh g_ppuEnh;
extern int g_overclockLines;  // extra vblank scanlines of CPU time (removes slowdown)

// cartridge (mapper 1 = MMC1, mapper 4 = MMC3)
bool cart_load(const uint8_t* data, int size);
void cart_unload(void);
extern int g_mapper;
void mapper_reset(void);
void mapper_write(uint16_t a, uint8_t v);
void mapper_update_maps(void);
void mapper_clock_irq(void);   // one PPU A12 rise (MMC3 scanline counter)
extern int g_prgBank[4];   // 8 KB bank index mapped at each PRG window
extern int g_nbanks8;
uint8_t cart_prg_byte(int bank8, int off);  // PRG ROM by 8 KB bank

// PPU
void ppu_reset(void);
void ppu_run(int dots);
int ppu_dots_to_event(void);
uint8_t ppu_read_reg(uint16_t a);
void ppu_write_reg(uint16_t a, uint8_t v);
void ppu_build_palette(void);
extern bool g_frameDone;

// APU
void apu_reset(void);
void apu_run(int cycles);
uint8_t apu_read_status(void);
void apu_write(uint16_t a, uint8_t v);
int apu_take_samples(int16_t* out, int max);  // mono samples since the last call
extern double g_apuCyclesPerSample;          // CPU cycles per output sample (rate control)
