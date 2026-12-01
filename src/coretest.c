// Headless core check: dd_coretest GAME(1-4) ROM FRAMES [press spec] [ext] [i] -> coretest_<frame>.bmp
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rt.h"
#include "cpu_rt.h"
#include "nes.h"
#include "games.h"
#include "widescreen.h"
#include "dd1_wide.h"
#include "dd23_wide.h"
extern void (*g_dbgIoWrite)(uint16_t a, uint8_t v);
static FILE* s_ioLog; static int s_fr;
static void io_log(uint16_t a, uint8_t v) {
  if (a < 0x4000) fprintf(s_ioLog, "%d %04X %04X %02X v=%04X\n", s_fr, g_cpu.pc, 0x2000 | (a & 7), v, g_m.ppu.v);
  else if (getenv("DD_APU") && a < 0x4018 && a != 0x4014 && a != 0x4016)  // sound registers too
    fprintf(s_ioLog, "%d %04X %04X %02X\n", s_fr, g_cpu.pc, a, v);
}
extern void (*g_dbgStep)(uint16_t pc);
// DD_QWATCH: print the code path that queues a vertical nametable-2 strip in Double Dragon's
// PPU queue ($0528 ring, write index $E4)
static uint16_t s_hist[256]; static uint8_t s_hpos, s_lastE4;
// DD_QW2=1: the same for Double Dragon II ($04B1 buffer, write index $05BC; entries
// [hi, lo, ctrl bits, count, data...])
static void qwatch2(uint16_t pc) {
  s_hist[s_hpos++] = pc;
  uint8_t e = g_ram[0x5BC];
  if (e != s_lastE4) {
    uint8_t o = s_lastE4;
    uint8_t hi = g_ram[0x4B1 + o], lo = g_ram[0x4B1 + (uint8_t)(o + 1)], ct = g_ram[0x4B1 + (uint8_t)(o + 2)], n = g_ram[0x4B1 + (uint8_t)(o + 3)];
    static int shown;
    if ((hi & 0xF0) == 0x20 && (ct & 4) && shown++ < 6) {
      printf("fr %d: queued %02X%02X ctl %02X n %d at pc %04X banks %d,%d; path:", s_fr, hi, lo, ct, n, pc, g_prgBank[0], g_prgBank[1]);
      for (int k = 0; k < 256; k++) { uint16_t q = s_hist[(uint8_t)(s_hpos + k)]; if (q) printf(" %04X", q); }
      printf("\n");
    }
    s_lastE4 = e;
  }
}
static void qwatch(uint16_t pc) {
  s_hist[s_hpos++] = pc;
  uint8_t e4 = g_ram[0xE4];
  if (e4 != s_lastE4) {
    uint8_t o = s_lastE4;
    uint8_t hi = g_ram[0x528 + o], lo = g_ram[0x528 + (uint8_t)(o + 1)], ln = g_ram[0x528 + (uint8_t)(o + 2)];
    if ((hi & 0xF8) == 0x28 && (ln & 1) && !(hi & 0x80)) {
      printf("fr %d: queued %02X%02X len %02X at pc %04X banks %d,%d; path:", s_fr, hi, lo, ln, pc, g_prgBank[0], g_prgBank[1]);
      for (int k = 0; k < 256; k++) { uint16_t q = s_hist[(uint8_t)(s_hpos + k)]; if (q) printf(" %04X", q); }
      printf("\n  data:");
      for (int k = 0; k < (ln >> 1) + 1; k++) printf(" %02X", g_ram[0x528 + (uint8_t)(o + 3 + k)]);
      printf("\n  ram DB=%02X DC=%02X DD=%02X DE=%02X 39=%02X FD=%02X FC=%02X\n", g_ram[0xDB], g_ram[0xDC], g_ram[0xDD], g_ram[0xDE], g_ram[0x39], g_ram[0xFD], g_ram[0xFC]);
    }
    s_lastE4 = e4;
  }
}
static void save_bmp(const char* path, int ext) {
  int w = 256 + 2 * ext, h = 240;
  FILE* f = fopen(path, "wb"); if (!f) return;
  int rs = w * 3, pad = (4 - rs % 4) % 4, sz = 54 + (rs + pad) * h;
  unsigned char hd[54] = {'B','M'}; *(int*)(hd+2)=sz; *(int*)(hd+10)=54; *(int*)(hd+14)=40; *(int*)(hd+18)=w; *(int*)(hd+22)=h;
  *(short*)(hd+26)=1; *(short*)(hd+28)=24; fwrite(hd,1,54,f);
  for (int y = h - 1; y >= 0; y--) { for (int x = 0; x < w; x++) { uint32_t c = g_fb[y*PPU_FB_W + PPU_MAX_EXT - ext + x]; unsigned char b[3]={c&255,(c>>8)&255,(c>>16)&255}; fwrite(b,1,3,f);} for(int k=0;k<pad;k++) fputc(0,f);} fclose(f);
}
int main(int argc, char** argv) {
  if (argc < 4) { printf("usage: dd_coretest GAME ROM FRAMES [press] [ext] [i]\n"); return 1; }
  const GameInfo* g = &g_games[atoi(argv[1]) - 1];
  FILE* f = fopen(argv[2], "rb"); if (!f) return 1; fseek(f,0,SEEK_END); long n = ftell(f); fseek(f,0,SEEK_SET);
  uint8_t* d = malloc(n); fread(d,1,n,f); fclose(f);
  if (!rt_init(d, (int)n, g->table, *g->count, g->lagAddr)) { printf("init failed\n"); return 1; }
  g_curGame = atoi(argv[1]) - 1;
  dd1_wide_attach(g_curGame == 0);
  dd23_wide_attach(g_curGame);
  if (getenv("DD_QWATCH")) { g_dbgStep = qwatch; g_rtForceInterp = true; }
  if (getenv("DD_QW2")) { g_dbgStep = qwatch2; g_rtForceInterp = true; }
  int frames = atoi(argv[3]); const char* press = argc > 4 ? argv[4] : "";
  int ext = argc > 5 ? atoi(argv[5]) : 0; g_ppuEnh.ext = ext;
  g_ppuEnh.noSpriteLimit = getenv("DD_NOLIMIT") != NULL;
  g_wsNoOrder = getenv("DD_NOORDER") != NULL;
  if (argc > 6 && argv[6][0]=='i') g_rtForceInterp = true;
  rt_set_entries_path("coretest_entries.txt");
  if (getenv("DD_OC")) g_overclockLines = atoi(getenv("DD_OC")) * 262;
  int histFrom = getenv("DD_HIST") ? atoi(getenv("DD_HIST")) : 0;
  for (int fr = 1; fr <= frames; fr++) {
    if (histFrom && fr == histFrom) g_pcHist = calloc(65536, 4);
    // press spec: BITS@FRAME+LEN,...  (bits: 1=A 2=B 4=Sel 8=Start 16=Up 32=Dn 64=L 128=R)
    uint8_t b = 0; const char* p = press;
    while (*p) { int bits=strtol(p,(char**)&p,10), at=0, len=1; if(*p=='@'){p++; at=strtol(p,(char**)&p,10);} if(*p=='+'){p++; len=strtol(p,(char**)&p,10);} if(fr>=at&&fr<at+len) b|=bits; if(*p==',')p++; else break; }
    // DD_RAND=frame: from that frame on (to DD_RANDEND), mash random A/B/directions (coverage runs)
    if (getenv("DD_RAND") && fr >= atoi(getenv("DD_RAND")) && (!getenv("DD_RANDEND") || fr < atoi(getenv("DD_RANDEND")))) {
      static uint32_t seed = 0, held = 0; if (!seed) seed = getenv("DD_SEED") ? (uint32_t)atoi(getenv("DD_SEED")) : 12345u;
      if (fr % 6 == 0) { seed = seed * 1103515245u + 12345u; held = (seed >> 16) & 0xF3; }
      b |= (uint8_t)held;
    }
    // DD_MASH=bits: from frame 820 on, press those buttons 2 frames out of every 6
    if (getenv("DD_MASH") && fr >= 820 && fr % 6 < 2 && (!getenv("DD_MASHEND") || fr < atoi(getenv("DD_MASHEND")))) b |= (uint8_t)atoi(getenv("DD_MASH"));
    g_padState[0] = b;
    s_fr = fr;
    if (getenv("DD_IOLOG")) { int f0 = atoi(getenv("DD_IOLOG")); if (fr == f0) { s_ioLog = fopen("iolog.txt", "w"); g_dbgIoWrite = io_log; } if (fr == f0 + 120 && s_ioLog) { g_dbgIoWrite = NULL; fclose(s_ioLog); s_ioLog = NULL; } }
    // DD_POKE=FRAME:ADDR=VAL,...  (hex addr/val): write RAM before that frame (test only)
    for (const char* q = getenv("DD_POKE"); q && *q;) {
      int at = (int)strtol(q, (char**)&q, 10), ad = 0, v = 0;
      if (*q == ':') ad = (int)strtol(q + 1, (char**)&q, 16);
      if (*q == '=') v = (int)strtol(q + 1, (char**)&q, 16);
      if (fr == at) g_ram[ad & 0x7ff] = (uint8_t)v;
      if (*q == ',') q++; else break;
    }
    // DD_HOLD=ADDR=VAL,... (hex): keep RAM at a value every frame from 900 on (test only)
    for (const char* q = getenv("DD_HOLD"); q && *q && fr >= 900;) {
      int ad = (int)strtol(q, (char**)&q, 16), v = 0;
      if (*q == '=') v = (int)strtol(q + 1, (char**)&q, 16);
      g_ram[ad & 0x7ff] = (uint8_t)v;
      if (*q == ',') q++; else break;
    }
    rt_run_frame();
    {  // the sound output (48 kHz mono 16-bit raw); DD_WAV=file keeps it, otherwise dropped
      static int16_t snd[8192]; static FILE* wf; int ns;
      if (getenv("DD_WAV") && !wf) wf = fopen(getenv("DD_WAV"), "wb");
      while ((ns = apu_take_samples(snd, 8192)) > 0) if (wf) fwrite(snd, 2, ns, wf);
    }
    if (getenv("DD_RAMLOG") && fr % atoi(getenv("DD_RAMLOG")) == 0) {  // all RAM every N frames
      static FILE* rl; if (!rl) rl = fopen("ramlog.bin", "wb");
      int32_t f32 = fr; fwrite(&f32, 4, 1, rl); fwrite(g_ram, 1, 0x800, rl); fflush(rl);
    }
    if (getenv("DD_RAMDUMP")) {  // raw RAM + playfield scroll per frame, 60 frames from the given one
      static FILE* rf;
      int f0 = atoi(getenv("DD_RAMDUMP"));
      if (fr == f0) rf = fopen("ramdump.bin", "wb");
      if (rf && fr >= f0 && fr < f0 + 60) { int16_t sc = g_lineScroll[100]; fwrite(&sc, 2, 1, rf); fwrite(g_ram, 1, 0x800, rf); }
      if (rf && fr == f0 + 59) { fclose(rf); rf = NULL; }
    }
    if (getenv("DD_TRACE") && fr >= atoi(getenv("DD_TRACE")) && fr < atoi(getenv("DD_TRACE")) + 12)
      printf("fr %d pc=%04X F1=%02X F4=%02X irq: en=%d pend=%d latch=%d cnt=%d ctrl=%02X mask=%02X I=%d irqs=%u EC=%02X sp=%02X\n", fr, g_cpu.pc, g_ram[0xf1], g_ram[0xf4],
             g_m.mmc3.irqEnabled, g_m.mmc3.irqPending, g_m.mmc3.irqLatch, g_m.mmc3.irqCounter, g_m.ppu.ctrl, g_m.ppu.mask, g_cpu.i, g_rtStats.frameIrqs, g_ram[0xec], g_cpu.s);
    if (getenv("DD_RAM") && getenv("DD_TRACE") && fr >= atoi(getenv("DD_TRACE")) && fr < atoi(getenv("DD_TRACE")) + 12) {
      printf("   ram:");
      for (const char* q = getenv("DD_RAM"); *q;) { int ad = (int)strtol(q, (char**)&q, 16); printf(" %03X=%02X", ad, g_ram[ad & 0x7ff]); if (*q == ',') q++; else break; }
      printf("  pad=%02X mmc1 ctrl=%02X prg=%02X banks=%d,%d,%d,%d\n", g_padState[0], g_m.mmc1.ctrl, g_m.mmc1.prg, g_prgBank[0], g_prgBank[1], g_prgBank[2], g_prgBank[3]);
    }
    // DD_WATCH=addr,addr (hex): print the frame and values whenever one of them changes
    if (getenv("DD_WATCH")) {
      static uint8_t last[16]; static int nw = -1; char line[256]; int pos = 0, k = 0; bool ch = false;
      for (const char* q = getenv("DD_WATCH"); *q && k < 16; k++) {
        int ad = (int)strtol(q, (char**)&q, 16); uint8_t v = g_ram[ad & 0x7ff];
        if (nw < 0 || v != last[k]) ch = true;
        last[k] = v; pos += snprintf(line + pos, sizeof(line) - pos, " %03X=%02X", ad, v);
        if (*q == ',') q++; else { k++; break; }
      }
      if (ch) printf("fr %d:%s\n", fr, line);
      nw = k;
    }
    // DD_DUMP=A-B: write every frame from A to B
    if (getenv("DD_DUMP")) {
      int a = 0, bb = 0; sscanf(getenv("DD_DUMP"), "%d-%d", &a, &bb);
      if (fr >= a && fr <= bb && fr % 100) { char nm[64]; snprintf(nm, 64, "coretest_%04d.bmp", fr); save_bmp(nm, ext); }
    }
    if (getenv("DD_LIMTEST") && fr % 500 == 0) {
      extern int dd1_wide_debug_limit(int camX);
      printf("fr %d cam=%02X%02X area %d/%d: limit(7000)=%d limit(0)=%d limit(cam)=%d\n", fr, g_ram[0xDC], g_ram[0xDB], g_ram[0x3D], g_ram[0x3E],
             dd1_wide_debug_limit(0x7000), dd1_wide_debug_limit(0), dd1_wide_debug_limit((g_ram[0xDC] << 8) | g_ram[0xDB]));
    }
    if (getenv("DD_NTCMP") && fr >= atoi(getenv("DD_NTCMP")) && fr < atoi(getenv("DD_NTCMP")) + 8) {
      extern bool dd1_wide_debug_build(int wc, uint8_t* tiles, uint8_t* ok);
      int cam = ((g_ram[0xDC] << 8) | g_ram[0xDB]) - (int8_t)g_ram[0x39], c0 = cam >> 3;
      printf("fr %d cam %d (fine %d) mismatches per column from c0-1:", fr, cam, cam & 7);
      for (int wc = c0 - 1; wc <= c0 + 33; wc++) {
        uint8_t t[60], ok[60]; int bad = 0;
        dd1_wide_debug_build(wc, t, ok);
        for (int r = 0; r < 60; r++) if (ok[r] && g_m.ppu.nt[(r / 30) * 0x400 + (r % 30) * 32 + (wc & 31)] != t[r]) bad++;
        printf(" %d", bad);
      }
      printf("\n");
    }
    if (getenv("DD_ORDER") && fr >= atoi(getenv("DD_ORDER"))) {  // the front and back visible sprite by draw order
      int f = -1, b = -1;
      for (int i = 0; i < 64; i++) if (g_m.ppu.oam[i * 4] < 0xEF) {
        if (f < 0 || g_sprKey[i] < g_sprKey[f]) f = i;
        if (b < 0 || g_sprKey[i] > g_sprKey[b]) b = i;
      }
      if (f >= 0) printf("order %d front=%02X@%d back=%02X@%d\n", fr, g_m.ppu.oam[f * 4 + 1], f, g_m.ppu.oam[b * 4 + 1], b);
    }
    if (getenv("DD_OAM") && fr >= atoi(getenv("DD_OAM")) && fr < atoi(getenv("DD_OAM")) + (getenv("DD_OAMN") ? atoi(getenv("DD_OAMN")) : 1)) { printf("oamframe %d\n", fr);
      for (int i = 0; i < 64; i++) if (g_m.ppu.oam[i * 4] < 0xEF)
        printf("oam %2d: y=%3d tile=%02X attr=%02X x=%3d\n", i, g_m.ppu.oam[i * 4], g_m.ppu.oam[i * 4 + 1], g_m.ppu.oam[i * 4 + 2], g_m.ppu.oam[i * 4 + 3]);
    }
    if (getenv("DD_COLTEST") && fr == atoi(getenv("DD_COLTEST"))) {
      extern bool dd1_wide_debug_build(int wc, uint8_t* tiles, uint8_t* ok);
      int c0 = getenv("DD_COL0") ? atoi(getenv("DD_COL0")) : 0, c1 = getenv("DD_COL1") ? atoi(getenv("DD_COL1")) : 64;
      for (int wc = c0; wc < c1; wc++) {
        uint8_t t[60], ok[60];
        bool r = dd1_wide_debug_build(wc, t, ok);
        printf("col %4d %d:", wc, r);
        for (int k = 0; k < 60; k++) if (ok[k]) printf(" %02X", t[k]);
        printf("\n");
      }
    }
    if (g_cpuJammed) { printf("JAMMED at frame %d pc=%04X banks %d,%d\n", fr, g_cpu.pc, g_prgBank[0], g_prgBank[1]); break; }
    if (getenv("DD_W23") && fr % 100 == 0) {
      extern void dd23_wide_debug(int*, int*, int*, int*, int*, int*);
      int v, lo, hi, sp, rows, same; dd23_wide_debug(&v, &lo, &hi, &sp, &rows, &same);
      printf("w23 fr %d valid %d lo %d hi %d split %d rows %d same %d\n", fr, v, lo, hi, sp, rows, same);
    }
    if (fr % 100 == 0 || fr == frames) { char nm[64]; snprintf(nm, 64, "coretest_%04d.bmp", fr); save_bmp(nm, ext);
      printf("frame %d blocks=%u interp=%u pc=%04X new=%d\n", fr, g_rtStats.frameBlocks, g_rtStats.frameInterp, g_cpu.pc, g_rtStats.newEntries); }
  }
  if (g_pcHist) {
    for (int k = 0; k < 40; k++) {
      int best = 0;
      for (int a = 1; a < 65536; a++) if (g_pcHist[a] > g_pcHist[best]) best = a;
      if (!g_pcHist[best]) break;
      printf("pc %04X x%u\n", best, g_pcHist[best]);
      g_pcHist[best] = 0;
    }
  }
  rt_flush_entries();
  return 0;
}
