// NES APU (2A03 sound): two pulse channels, triangle, noise, DMC, frame counter, the
// non-linear mixer and the console's output filters. Runs one CPU cycle at a time.
#include <string.h>
#include "nes.h"

double g_apuCyclesPerSample = 1789773.0 / 48000.0;
static int16_t s_out[8192];
static int s_nout;

static const uint8_t kLen[32] = {10, 254, 20, 2, 40, 4, 80, 6, 160, 8, 60, 10, 14, 12, 26, 14,
                                 12, 16, 24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30};
static const uint8_t kDuty[4][8] = {{0, 1, 0, 0, 0, 0, 0, 0}, {0, 1, 1, 0, 0, 0, 0, 0},
                                    {0, 1, 1, 1, 1, 0, 0, 0}, {1, 0, 0, 1, 1, 1, 1, 1}};
static const uint8_t kTri[32] = {15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0,
                                 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
static const uint16_t kNoise[16] = {4, 8, 16, 32, 64, 96, 128, 160, 202, 254, 380, 508, 762, 1016, 2034, 4068};
static const uint16_t kDmc[16] = {428, 380, 340, 320, 286, 254, 226, 214, 190, 160, 142, 128, 106, 84, 72, 54};
static float s_pulseTab[31], s_tndTab[203];

void apu_reset(void) {
  Apu* a = &g_m.apu;
  memset(a, 0, sizeof(*a));
  a->nShift = 1;
  a->nPeriod = kNoise[0];
  a->dRate = kDmc[0];
  a->dSilent = 1;
  for (int i = 0; i < 31; i++) s_pulseTab[i] = i ? 95.52f / (8128.0f / i + 100.0f) : 0;
  for (int i = 0; i < 203; i++) s_tndTab[i] = i ? 163.67f / (24329.0f / i + 100.0f) : 0;
  s_nout = 0;
}

// ------------------------------------------------------------------ channel helpers
// A negated change never mutes the channel: with shift 0, pulse 1's target is period - period - 1
// = -1, which must not wrap to a huge value (games write $4001 = $08 exactly to keep low notes
// from being muted; Double Dragon's title music lost its whole pulse 1 voice that way).
static uint16_t sweep_target(Pulse* p, int ch) {
  int ch_ = p->period >> p->swShift;
  if (p->swNeg) {
    int t = p->period - ch_ - (ch == 0 ? 1 : 0);
    return (uint16_t)(t < 0 ? 0 : t);
  }
  return (uint16_t)(p->period + ch_);
}
static bool pulse_muted(Pulse* p, int ch) { return p->period < 8 || sweep_target(p, ch) > 0x7ff; }

static void quarter_frame(Apu* a) {
  for (int i = 0; i < 2; i++) {
    Pulse* p = &a->p[i];
    if (p->envStart) { p->envStart = 0; p->envVol = 15; p->envDiv = p->vol; }
    else if (p->envDiv) p->envDiv--;
    else { p->envDiv = p->vol; if (p->envVol) p->envVol--; else if (p->halt) p->envVol = 15; }
  }
  if (a->nEnvStart) { a->nEnvStart = 0; a->nEnvVol = 15; a->nEnvDiv = a->nVol; }
  else if (a->nEnvDiv) a->nEnvDiv--;
  else { a->nEnvDiv = a->nVol; if (a->nEnvVol) a->nEnvVol--; else if (a->nHalt) a->nEnvVol = 15; }
  if (a->tLinFlag) a->tLin = a->tLinReload;
  else if (a->tLin) a->tLin--;
  if (!a->tHalt) a->tLinFlag = 0;
}

static void half_frame(Apu* a) {
  for (int i = 0; i < 2; i++) {
    Pulse* p = &a->p[i];
    if (p->len && !p->halt) p->len--;
    if (p->swDiv == 0 && p->swEn && p->swShift && !pulse_muted(p, i)) p->period = sweep_target(p, i);
    if (p->swDiv == 0 || p->swReload) { p->swDiv = p->swPeriod; p->swReload = 0; }
    else p->swDiv--;
  }
  if (a->tLen && !a->tHalt) a->tLen--;
  if (a->nLen && !a->nHalt) a->nLen--;
}

static void dmc_fetch(Apu* a) {
  if (a->dBufFull || !a->dRemain) return;
  a->dBuf = RD(a->dCurAddr);
  g_cyc += 0;  // the 4-cycle DMA stall is not modelled
  a->dBufFull = 1;
  a->dCurAddr = a->dCurAddr == 0xffff ? 0x8000 : a->dCurAddr + 1;
  if (--a->dRemain == 0) {
    if (a->dLoop) { a->dCurAddr = a->dAddr; a->dRemain = a->dLen; }
    else if (a->dIrqEn) a->dIrq = 1;
  }
}

static void apu_cycle(Apu* a) {
  // frame counter
  a->fCycle++;
  if (a->fMode == 0) {
    if (a->fCycle == 7457 || a->fCycle == 22371) quarter_frame(a);
    else if (a->fCycle == 14913) { quarter_frame(a); half_frame(a); }
    else if (a->fCycle == 29829) { quarter_frame(a); half_frame(a); if (!a->fInhibit) a->fIrq = 1; }
    else if (a->fCycle >= 29830) { a->fCycle = 0; if (!a->fInhibit) a->fIrq = 1; }
  } else {
    if (a->fCycle == 7457 || a->fCycle == 22371) quarter_frame(a);
    else if (a->fCycle == 14913 || a->fCycle == 37281) { quarter_frame(a); half_frame(a); }
    else if (a->fCycle >= 37282) a->fCycle = 0;
  }
  if (a->fResetDelay > 0 && --a->fResetDelay == 0) {
    a->fCycle = 0;
    if (a->fMode) { quarter_frame(a); half_frame(a); }
  }
  // triangle: every CPU cycle
  if (a->tTimer == 0) {
    a->tTimer = a->tPeriod;
    if (a->tLen && a->tLin && a->tPeriod >= 2) a->tSeq = (a->tSeq + 1) & 31;
  } else a->tTimer--;
  // noise: its period table (kNoise) is in CPU cycles, so it steps every CPU cycle (it was
  // stepped every other one, which put all the drums and effects an octave low)
  if (a->nTimer == 0) {
    a->nTimer = a->nPeriod - 1;
    int fb = (a->nShift & 1) ^ ((a->nShift >> (a->nMode ? 6 : 1)) & 1);
    a->nShift = (uint16_t)((a->nShift >> 1) | (fb << 14));
  } else a->nTimer--;
  // pulses: every other cycle
  if (a->cycle & 1) {
    for (int i = 0; i < 2; i++) {
      Pulse* p = &a->p[i];
      if (p->timer == 0) { p->timer = p->period; p->seq = (p->seq + 1) & 7; }
      else p->timer--;
    }
  }
  // DMC (timer in CPU cycles)
  if (a->dTimer == 0) {
    a->dTimer = a->dRate - 1;
    if (!a->dSilent) {
      if (a->dShift & 1) { if (a->dOut <= 125) a->dOut += 2; }
      else if (a->dOut >= 2) a->dOut -= 2;
    }
    a->dShift >>= 1;
    if (a->dBits) a->dBits--;
    if (a->dBits == 0) {
      a->dBits = 8;
      if (a->dBufFull) { a->dShift = a->dBuf; a->dBufFull = 0; a->dSilent = 0; }
      else a->dSilent = 1;
      dmc_fetch(a);
    }
  } else a->dTimer--;
  a->cycle++;

  // mixer
  int p0 = 0, p1 = 0;
  for (int i = 0; i < 2; i++) {
    Pulse* p = &a->p[i];
    if (p->len && !pulse_muted(p, i) && kDuty[p->duty][p->seq]) {
      int v = p->constVol ? p->vol : p->envVol;
      if (i == 0) p0 = v; else p1 = v;
    }
  }
  int t = kTri[a->tSeq];
  int n = (a->nLen && !(a->nShift & 1)) ? (a->nConst ? a->nVol : a->nEnvVol) : 0;
  float out = s_pulseTab[p0 + p1] + s_tndTab[3 * t + 2 * n + a->dOut];
  a->sampleSum += out;
  a->sampleCnt++;
  a->sampleAcc += 1.0;
  if (a->sampleAcc >= g_apuCyclesPerSample) {
    a->sampleAcc -= g_apuCyclesPerSample;
    float x = (float)(a->sampleSum / a->sampleCnt);
    a->sampleSum = 0;
    a->sampleCnt = 0;
    // high-pass 90 Hz, high-pass 440 Hz, low-pass 14 kHz (at 48 kHz)
    float y1 = 0.988356f * (a->hp1y + x - a->hp1x); a->hp1x = x; a->hp1y = y1;
    float y2 = 0.945484f * (a->hp2y + y1 - a->hp2x); a->hp2x = y1; a->hp2y = y2;
    a->lp += 0.6470f * (y2 - a->lp);
    float s = a->lp * 1.6f;
    if (s > 1) s = 1;
    if (s < -1) s = -1;
    if (s_nout < (int)(sizeof(s_out) / sizeof(s_out[0]))) s_out[s_nout++] = (int16_t)(s * 32767);
  }
}

void apu_run(int cycles) {
  Apu* a = &g_m.apu;
  while (cycles-- > 0) apu_cycle(a);
}

int apu_take_samples(int16_t* out, int max) {
  int n = s_nout < max ? s_nout : max;
  memcpy(out, s_out, n * sizeof(int16_t));
  memmove(s_out, s_out + n, (s_nout - n) * sizeof(int16_t));
  s_nout -= n;
  return n;
}

// ------------------------------------------------------------------ registers
uint8_t apu_read_status(void) {
  Apu* a = &g_m.apu;
  uint8_t r = (a->p[0].len ? 1 : 0) | (a->p[1].len ? 2 : 0) | (a->tLen ? 4 : 0) | (a->nLen ? 8 : 0) |
              (a->dRemain ? 0x10 : 0) | (a->fIrq ? 0x40 : 0) | (a->dIrq ? 0x80 : 0);
  a->fIrq = 0;
  return r;
}

void apu_write(uint16_t addr, uint8_t v) {
  Apu* a = &g_m.apu;
  if (addr <= 0x4007) {
    Pulse* p = &a->p[(addr >> 2) & 1];
    switch (addr & 3) {
      case 0: p->duty = v >> 6; p->halt = (v >> 5) & 1; p->constVol = (v >> 4) & 1; p->vol = v & 15; break;
      case 1: p->swEn = v >> 7; p->swPeriod = (v >> 4) & 7; p->swNeg = (v >> 3) & 1; p->swShift = v & 7; p->swReload = 1; break;
      case 2: p->period = (p->period & 0x700) | v; break;
      case 3:
        p->period = (uint16_t)((p->period & 0xff) | ((v & 7) << 8));
        if (p->enabled) p->len = kLen[v >> 3];
        p->seq = 0;
        p->envStart = 1;
        break;
    }
    return;
  }
  switch (addr) {
    case 0x4008: a->tHalt = v >> 7; a->tLinReload = v & 0x7f; break;
    case 0x400a: a->tPeriod = (a->tPeriod & 0x700) | v; break;
    case 0x400b:
      a->tPeriod = (uint16_t)((a->tPeriod & 0xff) | ((v & 7) << 8));
      if (a->tEn) a->tLen = kLen[v >> 3];
      a->tLinFlag = 1;
      break;
    case 0x400c: a->nHalt = (v >> 5) & 1; a->nConst = (v >> 4) & 1; a->nVol = v & 15; break;
    case 0x400e: a->nMode = v >> 7; a->nPeriod = kNoise[v & 15]; break;
    case 0x400f: if (a->nEn) a->nLen = kLen[v >> 3]; a->nEnvStart = 1; break;
    case 0x4010:
      a->dIrqEn = v >> 7; a->dLoop = (v >> 6) & 1; a->dRate = kDmc[v & 15];
      if (!a->dIrqEn) a->dIrq = 0;
      break;
    case 0x4011: a->dOut = v & 0x7f; break;
    case 0x4012: a->dAddr = (uint16_t)(0xc000 + v * 64); break;
    case 0x4013: a->dLen = (uint16_t)(v * 16 + 1); break;
    case 0x4015:
      a->p[0].enabled = v & 1; if (!(v & 1)) a->p[0].len = 0;
      a->p[1].enabled = (v >> 1) & 1; if (!(v & 2)) a->p[1].len = 0;
      a->tEn = (v >> 2) & 1; if (!(v & 4)) a->tLen = 0;
      a->nEn = (v >> 3) & 1; if (!(v & 8)) a->nLen = 0;
      a->dIrq = 0;
      if (!(v & 16)) a->dRemain = 0;
      else if (!a->dRemain) { a->dCurAddr = a->dAddr; a->dRemain = a->dLen; dmc_fetch(a); }
      break;
    case 0x4017:
      a->fMode = v >> 7; a->fInhibit = (v >> 6) & 1;
      if (a->fInhibit) a->fIrq = 0;
      a->fResetDelay = (a->cycle & 1) ? 4 : 3;
      break;
  }
}
