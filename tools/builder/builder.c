// builder.exe: builds DoubleDragonCollection.exe from the user's own Double Dragon NES ROMs.
// Finds the three ROMs (this folder, the paths used last time, or asks for them), checks each is
// the dump this port is made for, then runs build.bat, which recompiles every game it has a ROM
// for and puts DoubleDragonCollection.exe + SDL2.dll in this folder. Games without a ROM are
// still listed in the launcher, greyed out; run the builder again once you have them.
// usage: builder.exe [--rom=PATH ...] [--nopause]
#include <windows.h>
#include <bcrypt.h>
#include <commdlg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GAMES 3
// SHA-1 of the whole .nes file, and of everything after the 16-byte iNES header (so dumps that
// differ only in the header are accepted too)
static const struct {
  const char* id;
  const char* name;
  const char* file;
  const char* sha1File;
  const char* sha1Body;
} kGames[GAMES] = {
    {"dd1", "Double Dragon (USA)", "Double Dragon (USA).nes", "4315f8c3338367efca0adf695f1003e67cadb5dc",
     "96356da50ff4cd4e3d399181ac19dafbf298eea8"},
    {"dd2", "Double Dragon II - The Revenge (USA)", "Double Dragon II - The Revenge (USA).nes",
     "8b247787eeffd5c2bdce7810e5a628b40c7c2d24", "fdbf0a18ea677eec5f7437a80449b033526dd68b"},
    {"dd3", "Double Dragon III - The Sacred Stones (USA)", "Double Dragon III - The Sacred Stones (USA).nes",
     "c4eb74e7364e8baf70ed7370ea4bae5ac2eaeaa6", "15a70240cb7d6d029e67e6aa6c66f5987da68101"},
};

static char s_dir[MAX_PATH];
static int s_pause = 1;
static char s_rom[GAMES][MAX_PATH];

static void finish(int code) {
  if (s_pause) {
    printf("\nPress Enter to close.");
    fflush(stdout);
    getchar();
  }
  exit(code);
}

static int file_exists(const char* p) {
  DWORD a = GetFileAttributesA(p);
  return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static unsigned char* read_all(const char* p, long* n) {
  FILE* f = fopen(p, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END);
  *n = ftell(f);
  fseek(f, 0, SEEK_SET);
  unsigned char* d = malloc(*n > 0 ? *n : 1);
  if (d && fread(d, 1, *n, f) != (size_t)*n) { free(d); d = NULL; }
  fclose(f);
  return d;
}

static void sha1_hex(const unsigned char* d, long n, char out[41]) {
  unsigned char h[20] = {0};
  BCRYPT_ALG_HANDLE alg;
  if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA1_ALGORITHM, NULL, 0) == 0) {
    BCryptHash(alg, NULL, 0, (PUCHAR)d, (ULONG)n, h, 20);
    BCryptCloseAlgorithmProvider(alg, 0);
  }
  for (int i = 0; i < 20; i++) sprintf(out + i * 2, "%02x", h[i]);
}

// which game this file is (0..3), or -1
static int rom_game(const char* path) {
  long n;
  unsigned char* d = read_all(path, &n);
  if (!d) return -1;
  char a[41], b[41] = "";
  sha1_hex(d, n, a);
  if (n > 16 && !memcmp(d, "NES\x1a", 4)) sha1_hex(d + 16, n - 16, b);
  free(d);
  for (int g = 0; g < GAMES; g++)
    if (!strcmp(a, kGames[g].sha1File) || !strcmp(b, kGames[g].sha1Body)) return g;
  return -1;
}

// file it as whichever game it is; 1 if it was one of them
static int offer(const char* path) {
  if (!file_exists(path)) return 0;
  int g = rom_game(path);
  if (g < 0) return 0;
  if (!s_rom[g][0]) {
    char full[MAX_PATH];
    if (!GetFullPathNameA(path, MAX_PATH, full, NULL)) snprintf(full, sizeof(full), "%s", path);
    snprintf(s_rom[g], MAX_PATH, "%s", full);
  }
  return 1;
}

static int found_count(void) {
  int n = 0;
  for (int g = 0; g < GAMES; g++) n += s_rom[g][0] != 0;
  return n;
}

// the file dialog, several files at once
static void pick_roms(void) {
  static char buf[32 * MAX_PATH];
  OPENFILENAMEA ofn;
  memset(&ofn, 0, sizeof(ofn));
  buf[0] = 0;
  ofn.lStructSize = sizeof(ofn);
  ofn.lpstrFilter = "NES ROM (*.nes)\0*.nes\0All files\0*.*\0";
  ofn.lpstrFile = buf;
  ofn.nMaxFile = sizeof(buf);
  ofn.lpstrInitialDir = s_dir;
  ofn.lpstrTitle = "Select your Double Dragon NES ROMs (you can select several)";
  ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_ALLOWMULTISELECT | OFN_EXPLORER;
  if (!GetOpenFileNameA(&ofn)) return;
  const char* first = buf;
  const char* next = buf + strlen(buf) + 1;
  if (!*next) {  // one file: the whole path
    if (!offer(first)) printf("Not one of the Double Dragon ROMs this port is made for: %s\n", first);
    return;
  }
  for (; *next; next += strlen(next) + 1) {  // several: folder, then the names
    char p[MAX_PATH];
    snprintf(p, sizeof(p), "%s\\%s", first, next);
    if (!offer(p)) printf("Not one of the Double Dragon ROMs this port is made for: %s\n", p);
  }
}

// paths stored by a previous run (roms.txt, lines "dd1=C:\...")
static void load_roms_txt(void) {
  FILE* f = fopen("roms.txt", "r");
  if (!f) return;
  char line[MAX_PATH + 16];
  while (fgets(line, sizeof(line), f)) {
    line[strcspn(line, "\r\n")] = 0;
    char* eq = strchr(line, '=');
    if (eq) offer(eq + 1);
  }
  fclose(f);
}

static void find_roms(int argc, char** argv) {
  for (int i = 1; i < argc; i++)
    if (!strncmp(argv[i], "--rom=", 6) && !offer(argv[i] + 6))
      printf("Not one of the Double Dragon ROMs this port is made for: %s\n", argv[i] + 6);
  load_roms_txt();
  for (int g = 0; g < GAMES; g++) offer(kGames[g].file);
  WIN32_FIND_DATAA fd;
  HANDLE h = FindFirstFileA("*.nes", &fd);
  if (h != INVALID_HANDLE_VALUE) {
    do {
      if (found_count() == GAMES) break;
      offer(fd.cFileName);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
  }
  if (found_count() == 0 && s_pause) {
    printf("No Double Dragon ROMs in this folder - choose them in the window that opened...\n");
    pick_roms();
  }
}

static void write_roms_txt(void) {
  FILE* f = fopen("roms.txt", "w");
  if (!f) return;
  for (int g = 0; g < GAMES; g++)
    if (s_rom[g][0]) fprintf(f, "%s=%s\n", kGames[g].id, s_rom[g]);
  fclose(f);
}

// the game reads the ROM paths from ddcollection.ini ([roms] rom_dd1 = ...); keep the rest of the file
static void store_roms_in_ini(void) {
  long n = 0;
  unsigned char* old = read_all("ddcollection.ini", &n);
  FILE* f = fopen("ddcollection.ini", "wb");
  if (!f) { free(old); return; }
  int done[GAMES] = {0};
  if (old) {
    char* text = malloc(n + 1);
    memcpy(text, old, n);
    text[n] = 0;
    for (char* line = text; *line;) {
      char* end = strchr(line, '\n');
      size_t len = end ? (size_t)(end - line + 1) : strlen(line);
      char* p = line;
      while (*p == ' ' || *p == '\t') p++;
      int which = -1;
      for (int g = 0; g < GAMES; g++) {
        char key[16];
        snprintf(key, sizeof(key), "rom_%s", kGames[g].id);
        size_t k = strlen(key);
        if (!strncmp(p, key, k) && (p[k] == ' ' || p[k] == '=' || p[k] == '\t')) which = g;
      }
      if (which >= 0 && s_rom[which][0]) {
        fprintf(f, "rom_%s = %s\r\n", kGames[which].id, s_rom[which]);
        done[which] = 1;
      } else {
        fwrite(line, 1, len, f);
      }
      line += len;
    }
    free(text);
    free(old);
  }
  int header = 0;
  for (int g = 0; g < GAMES; g++)
    if (s_rom[g][0] && !done[g]) {
      if (!header) fprintf(f, "%s[roms]\r\n", old ? "\r\n" : "");
      header = 1;
      fprintf(f, "rom_%s = %s\r\n", kGames[g].id, s_rom[g]);
    }
  fclose(f);
}

static int run_build(void) {
  char cmd[2 * MAX_PATH];
  snprintf(cmd, sizeof(cmd), "cmd.exe /d /c \"\"%s\\build.bat\" Release\"", s_dir);
  STARTUPINFOA si;
  PROCESS_INFORMATION pi;
  memset(&si, 0, sizeof(si));
  si.cb = sizeof(si);
  if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, s_dir, &si, &pi)) return -1;
  WaitForSingleObject(pi.hProcess, INFINITE);
  DWORD code = 1;
  GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hProcess);
  CloseHandle(pi.hThread);
  return (int)code;
}

int main(int argc, char** argv) {
  setvbuf(stdout, NULL, _IONBF, 0);  // keep our lines in order with build.bat's output
  for (int i = 1; i < argc; i++)
    if (!strcmp(argv[i], "--nopause")) s_pause = 0;
  SetConsoleTitleA("Double Dragon NES Collection - Builder");
  GetModuleFileNameA(NULL, s_dir, sizeof(s_dir));
  char* slash = strrchr(s_dir, '\\');
  if (slash) *slash = 0;
  SetCurrentDirectoryA(s_dir);

  printf("Double Dragon NES Collection - Builder\n");
  printf("======================================\n\n");
  if (!file_exists("build.bat") || !file_exists("tools\\recomp.py")) {
    printf("This builder has to stay in the Double Dragon NES Collection folder (next to build.bat).\n");
    finish(1);
  }

  find_roms(argc, argv);
  if (found_count() == 0) {
    printf("No ROMs found. Put your Double Dragon .nes files in this folder and run the builder again.\n");
    finish(1);
  }
  for (int g = 0; g < GAMES; g++)
    printf("  %-44s %s\n", kGames[g].name, s_rom[g][0] ? "OK" : "not found (greyed out in the launcher)");
  printf("\nBuilding - this takes a few minutes...\n\n");

  write_roms_txt();
  int code = run_build();
  if (code != 0 || !file_exists("DoubleDragonCollection.exe")) {
    printf("\nThe build failed (see the messages above).\n");
    printf("You need: Python 3 (python.org) and Visual Studio Build Tools with \"Desktop development with C++\".\n");
    finish(1);
  }
  store_roms_in_ini();
  printf("\nDone! DoubleDragonCollection.exe is ready in this folder:\n  %s\\DoubleDragonCollection.exe\n", s_dir);
  printf("Settings, save states and screenshots are kept next to it. In a game, F2 or L3+R3 opens the menu.\n");
  finish(0);
  return 0;
}
