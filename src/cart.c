// Cartridge: iNES loading and the two mappers the Double Dragon games use:
// MMC1 (SxROM, mapper 1: Double Dragon) and MMC3 (TxROM, mapper 4: II and III).
#include <stdlib.h>
#include <string.h>
#include "nes.h"

static uint8_t* s_prg;
static uint8_t* s_chr;
static int s_prgSize, s_chrSize;
static bool s_chrRam;
int g_mapper;
int g_nbanks8;
int g_prgBank[4];
const uint8_t* g_prgmap[4];
const uint8_t* g_chrmap[8];

void cart_unload(void) {
  free(s_prg);
  free(s_chr);
  s_prg = s_chr = NULL;
  for (int i = 0; i < 4; i++) { g_prgmap[i] = NULL; g_prgBank[i] = 0; }
}

bool cart_load(const uint8_t* d, int size) {
  if (size < 16 || memcmp(d, "NES\x1a", 4) != 0) return false;
  int mapper = (d[6] >> 4) | (d[7] & 0xf0);
  if (mapper != 1 && mapper != 4) return false;
  int trainer = (d[6] & 4) ? 512 : 0;
  int prgSize = d[4] * 0x4000, chrSize = d[5] * 0x2000;
  if (16 + trainer + prgSize + chrSize > size || prgSize == 0) return false;
  cart_unload();
  g_mapper = mapper;
  s_prgSize = prgSize;
  s_chrSize = chrSize;
  s_prg = malloc(s_prgSize);
  memcpy(s_prg, d + 16 + trainer, s_prgSize);
  s_chrRam = s_chrSize == 0;
  if (!s_chrRam) {
    s_chr = malloc(s_chrSize);
    memcpy(s_chr, d + 16 + trainer + s_prgSize, s_chrSize);
  }
  g_nbanks8 = s_prgSize / 0x2000;
  mapper_reset();
  return true;
}

// a byte of PRG ROM by 8 KB bank (for game modules that read level data directly)
uint8_t cart_prg_byte(int bank8, int off) {
  if (!s_prg || bank8 < 0 || bank8 >= g_nbanks8) return 0;
  return s_prg[bank8 * 0x2000 + (off & 0x1fff)];
}

static void set_prg(const int b[4]) {
  int n = g_nbanks8;
  for (int i = 0; i < 4; i++) {
    int bank = ((b[i] % n) + n) % n;
    if (g_prgBank[i] != bank || !g_prgmap[i]) g_mapChanged = 1;
    g_prgBank[i] = bank;
    g_prgmap[i] = s_prg + bank * 0x2000;
  }
}

static void set_chr(const int c[8]) {
  uint8_t* chr = s_chrRam ? g_m.ppu.chrram : s_chr;
  int nc = s_chrRam ? 8 : s_chrSize / 0x400;
  for (int i = 0; i < 8; i++) g_chrmap[i] = chr + (((c[i] % nc) + nc) % nc) * 0x400;
}

// ------------------------------------------------------------------ MMC3
static void mmc3_update_maps(void) {
  Mmc3* m = &g_m.mmc3;
  int n = g_nbanks8;
  int b[4];
  if (m->sel & 0x40) { b[0] = n - 2; b[1] = m->r[7]; b[2] = m->r[6]; }
  else { b[0] = m->r[6]; b[1] = m->r[7]; b[2] = n - 2; }
  b[3] = n - 1;
  set_prg(b);
  int c[8];
  if (!(m->sel & 0x80)) {
    c[0] = m->r[0] & 0xfe; c[1] = m->r[0] | 1; c[2] = m->r[1] & 0xfe; c[3] = m->r[1] | 1;
    c[4] = m->r[2]; c[5] = m->r[3]; c[6] = m->r[4]; c[7] = m->r[5];
  } else {
    c[0] = m->r[2]; c[1] = m->r[3]; c[2] = m->r[4]; c[3] = m->r[5];
    c[4] = m->r[0] & 0xfe; c[5] = m->r[0] | 1; c[6] = m->r[1] & 0xfe; c[7] = m->r[1] | 1;
  }
  if (s_chrRam) for (int i = 0; i < 8; i++) c[i] = i;
  set_chr(c);
  g_m.mirror = (m->mirror & 1) ? MIRROR_HORZ : MIRROR_VERT;
}

static void mmc3_write(uint16_t a, uint8_t v) {
  Mmc3* m = &g_m.mmc3;
  switch (a & 0xe001) {
    case 0x8000: m->sel = v; mmc3_update_maps(); break;
    case 0x8001: m->r[m->sel & 7] = v; mmc3_update_maps(); break;
    case 0xa000: m->mirror = v & 1; mmc3_update_maps(); break;
    case 0xa001: m->ramProt = v; break;
    case 0xc000: m->irqLatch = v; break;
    case 0xc001: m->irqCounter = 0; m->irqReload = 1; break;
    case 0xe000: m->irqEnabled = 0; m->irqPending = 0; break;
    case 0xe001: m->irqEnabled = 1; break;
  }
}

// ------------------------------------------------------------------ MMC1
static void mmc1_update_maps(void) {
  Mmc1* m = &g_m.mmc1;
  int n16 = g_nbanks8 / 2, p = m->prg & 15, b16[2];
  switch ((m->ctrl >> 2) & 3) {
    case 0: case 1: b16[0] = p & ~1; b16[1] = p | 1; break;  // 32 KB
    case 2: b16[0] = 0; b16[1] = p; break;                    // $8000 fixed to the first bank
    default: b16[0] = p; b16[1] = n16 - 1; break;             // $C000 fixed to the last bank
  }
  int b[4] = {b16[0] * 2, b16[0] * 2 + 1, b16[1] * 2, b16[1] * 2 + 1};
  set_prg(b);
  int c4[2];
  if (m->ctrl & 0x10) { c4[0] = m->chr0; c4[1] = m->chr1; }  // two 4 KB banks
  else { c4[0] = m->chr0 & ~1; c4[1] = m->chr0 | 1; }        // one 8 KB bank
  int c[8];
  for (int i = 0; i < 8; i++) c[i] = s_chrRam ? i : c4[i >> 2] * 4 + (i & 3);
  set_chr(c);
  static const uint8_t mir[4] = {MIRROR_ONE_A, MIRROR_ONE_B, MIRROR_VERT, MIRROR_HORZ};
  g_m.mirror = mir[m->ctrl & 3];
}

static void mmc1_write(uint16_t a, uint8_t v) {
  Mmc1* m = &g_m.mmc1;
  // the serial port ignores a write on the cycle right after another (read-modify-write
  // instructions write twice in a row; only the first counts)
  bool consecutive = m->lastWrite && g_m.cpuCycles - m->lastWrite <= 1;
  m->lastWrite = g_m.cpuCycles;
  if (consecutive) return;
  if (v & 0x80) {
    m->shift = 0;
    m->count = 0;
    m->ctrl |= 0x0c;
    mmc1_update_maps();
    return;
  }
  m->shift = (uint8_t)((m->shift >> 1) | ((v & 1) << 4));
  if (++m->count < 5) return;
  uint8_t r = m->shift;
  m->shift = 0;
  m->count = 0;
  switch ((a >> 13) & 3) {
    case 0: m->ctrl = r; break;
    case 1: m->chr0 = r; break;
    case 2: m->chr1 = r; break;
    case 3: m->prg = r; break;
  }
  mmc1_update_maps();
}

// ------------------------------------------------------------------ dispatch
void mapper_reset(void) {
  memset(&g_m.mmc3, 0, sizeof(g_m.mmc3));
  memset(&g_m.mmc1, 0, sizeof(g_m.mmc1));
  if (g_mapper == 1) {
    g_m.mmc1.ctrl = 0x0c;  // power on: 16 KB at $8000 switchable, last bank fixed at $C000
  } else {
    Mmc3* m = &g_m.mmc3;
    m->r[0] = 0; m->r[1] = 2; m->r[2] = 4; m->r[3] = 5; m->r[4] = 6; m->r[5] = 7; m->r[6] = 0; m->r[7] = 1;
  }
  mapper_update_maps();
}

void mapper_update_maps(void) {
  if (g_mapper == 1) mmc1_update_maps();
  else mmc3_update_maps();
}

void mapper_write(uint16_t a, uint8_t v) {
  if (g_mapper == 1) mmc1_write(a, v);
  else mmc3_write(a, v);
}

// one rising edge of PPU A12 (once per rendered scanline)
void mapper_clock_irq(void) {
  if (g_mapper != 4) return;
  Mmc3* m = &g_m.mmc3;
  if (m->irqCounter == 0 || m->irqReload) {
    m->irqCounter = m->irqLatch;
    m->irqReload = 0;
  } else {
    m->irqCounter--;
  }
  if (m->irqCounter == 0 && m->irqEnabled) m->irqPending = 1;
}
