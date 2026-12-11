# Double Dragon NES Collection (v1.1)

An unofficial PC port of three NES Double Dragon games in one program, made by static recompilation.
Each game's 6502 code is translated to C (`tools/recomp.py`) and compiled into a native Windows
program. The NES picture, sound and cartridge hardware (MMC1 and MMC3) are reimplemented in `src/`.

![The game selection screen](docs/launcher.png)

![Double Dragon II in 16:9 extended view](docs/gameplay.png)

![The 3D viewer: box, cartridge and manual](docs/viewer.png)

| Game | Mapper | ROM file the build looks for | SHA-1 (whole .nes) |
|---|---|---|---|
| Double Dragon (USA) | MMC1 | `Double Dragon (USA).nes` | `4315f8c3338367efca0adf695f1003e67cadb5dc` |
| Double Dragon II - The Revenge (USA) | MMC3 | `Double Dragon II - The Revenge (USA).nes` | `8b247787eeffd5c2bdce7810e5a628b40c7c2d24` |
| Double Dragon III - The Sacred Stones (USA) | MMC3 | `Double Dragon III - The Sacred Stones (USA).nes` | `c4eb74e7364e8baf70ed7370ea4bae5ac2eaeaa6` |

**No game data is included.** You need your own dumps. A dump that differs only in its 16-byte
iNES header is accepted too, and the file names don't matter. Everything the build produces
(`gen/`, `build/`, `DoubleDragonCollection.exe`) contains code derived from the ROMs, so don't
share it. If a ROM is missing, its game still appears in the launcher, greyed out.

## Quick start
1. Install **Python 3** (https://www.python.org/downloads/) and **Build Tools for Visual Studio**
   (https://visualstudio.microsoft.com/downloads/) with the *Desktop development with C++* workload.
2. Put your Double Dragon `.nes` files in this folder, or pick them when the builder asks.
3. Run **builder.exe**. It identifies each ROM, recompiles the games and puts
   **DoubleDragonCollection.exe** in this folder.
4. Start DoubleDragonCollection.exe.

## Game selection screen
The launcher shows each game's box art with its title underneath. Click the art or the title to
start that game, or use the arrow keys / d-pad and Enter / A. The pictures and the sound are read
at startup from the files next to the exe, so you can replace any of them with your own:

- `double dragon 1.png`, `double dragon 2.png`, `double dragon iii.png`: the box art
- `logo.png`: the logo at the top (transparency is kept)
- `Double Dragon SFX (29).wav`: the sound played when you pick an item (16-bit WAV)

Any PNG/JPG/BMP that Windows can open works. A missing picture shows a plain card (or the title
as text, for the logo); without the WAV there is no sound. The text here and in the settings menu
uses the Double Dragon II pixel font, built into the program.

**Settings** (below the games) opens the settings menu. Everything set there applies to all three
games. The menu also has **Restart** (relaunches the program) and **Quit game**.

**Extras** (next to Settings) lists the three games; pick one for *View box*, *View cartridge* and
*View manual* (see [Extras](#extras-3d-box-cartridge-and-manual)).

## Extras: 3D box, cartridge and manual
Each game's box, cartridge and manual can be looked at in 3D. In a game: *Settings > Extras* (that
game's three). On the game selection screen: **Extras** (all three games). Turn them around, zoom in
on the artwork, and leaf through the manual page by page.

| Action | Mouse | Keyboard | Gamepad |
|---|---|---|---|
| Rotate | left-drag | arrow keys (Up / Down in the manual) | right stick |
| Pan | right-drag | | left stick |
| Zoom | wheel | + / - | triggers, D-pad Up / Down |
| Turn a page (manual) | click the left / right half | Left / Right, Page Up / Down, Space | LB / RB, D-pad Left / Right, A |
| Reset the view | | R or Home | Y |
| Show / hide the controls table | click *Controls* | C | X |
| Back to the menu | | Esc, F2 or Backspace | B, Start, L3 + R3 |

The pictures and the model are in `extras\` next to the exe: the cartridge model and its maps
(shared), and per game (`extras\dd1\`, `dd2\`, `dd3\`) the six box faces, the cartridge's colour
texture with that game's label, and the manual's pages. `tools\prepare_extras.py` (needs Pillow,
numpy and pypdf) makes them from `box art\`: `doubledragonN\box\*.jpg`, `doubledragonN\cartridge\label.png`,
`doubledragonN\manual.pdf`, and the NES cartridge model in `3D_model_NES_cartridge\` (the FBX in
its `source\NESCartridge.zip` and the textures beside it). The Double Dragon III manual is scanned
as two-page spreads; the tool splits them into pages.

## Settings menu
On the game selection screen, choose **Settings**. In a game, press **F2** or **L3 + R3** on a
gamepad; the game pauses while the menu is open. It is one shared menu, so a change made in a game
applies to the other two as well. Settings marked **[RESTART]** take effect after a restart:
in a game, use *Restart game* or go *Back to game selection* and start it again; on the selection
screen, use *Restart*.

- **Display**: fullscreen (borderless or exclusive), exclusive resolution up to
  **3840x2160 (4K)**, exclusive refresh rate **60 / 120 / 144 / 240 Hz**, render resolution up to 4K
  (supersampling), window size, VSync, and frame pacing (locks to 60/120/180/240 Hz for even motion).
  You can choose what the extra refreshes show on 120 Hz+ displays (repeat frames, black frame
  insertion or frame blending). Also: aspect ratio, integer scaling, border, FPS counter.
- **Screen effects**: CRT aperture grille, slot mask and shadow mask (with curvature), scanlines,
  LCD grid, composite video. Adjustable scanline, mask, bloom, vignette and frame-blending strength,
  plus upscaling filters.
- **Colour**: CRT-like colour profile, brightness, contrast, saturation, gamma.
- **Enhancements**
  - **Widescreen 16:9**: *extended view* draws more of the level at the sides, *stretch* widens
    the picture, and *zoom* fills 16:9 by cropping the top and bottom. Extended view needs to know
    the level beside the screen. Double Dragon (1) keeps
    only one screen's width there, so this port has the game's own level code build the columns
    beside the screen as well (in a scratch copy of the machine, so the game itself is unchanged).
    Double Dragon II and III (one engine) also keep one screen's width, but store their levels as
    whole screens in the ROM, so the sides are read straight from there (only screens drawn with
    the graphics already loaded are shown). In all three, characters are drawn in the sides too,
    and while the screen is locked (until a group of enemies is beaten) you can walk into them.
    Enemies still enter where the original screen edge was, because that is where the game creates
    them. The sides stay black on screens that aren't a level (title, mission intros, single rooms
    such as III's dojo) and beyond the ends of a level or the part the game lets the camera into.
  - **Smooth scrolling**: evens out uneven scrolling. Double Dragon, for example, scrolls 2 pixels
    every other frame; the background is shown at the average of the last two positions, so it
    moves 1 pixel every frame instead. On 120 Hz+ displays the refreshes in between keep it moving
    too. The background trails the game by at most half a step; sprites and the status bar stay
    exactly where the game puts them.
  - **Remove sprite flicker**: removes the 8-sprites-per-line limit, and keeps overlapping
    sprites in a steady order (Double Dragon II and III reverse their sprite list on some frames when
    several characters stand at about the same depth, which makes the character in front swap back
    and forth where two overlap; here the nearer one always stays in front).
  - **Remove slowdown**: gives the game 2x / 3x / 4x CPU time while the picture waits in vblank.
  - Turbo A / Turbo B buttons with adjustable speed.
- **Audio**: volume, sample rate [RESTART], latency [RESTART].
- **Keyboard / Gamepad** for players 1 and 2: every button can be rebound (two keys per button).
  The first connected gamepad is player 1 and the second is player 2.
- **Hotkeys**: save / load state (F5 / F7), screenshot (F12), fast forward (F4, hold), rewind
  (F3, hold, last 20 s). F2 (menu) and F11 (fullscreen) are fixed.
- **Gamepad shortcuts**: fast forward / rewind and save / load state on the triggers or shoulder
  buttons.
- **In a game**: Resume, Save / Load state, **Restart game**, **Back to game selection** and
  **Quit game**.

Default keys (player 1): arrows, X = A, Z = B, S / A = turbo A / B, Enter or Space = Start,
Right Shift = Select. Gamepad: south = A, west = B, east / north = turbo.

Save states (`dd1.state` ... `dd3.state`) and screenshots are kept per game next to the exe.
The settings live in `ddcollection.ini`.

Note: on the Double Dragon (1) title screen, the game wants **Select** to bring up the mode menu,
just like the original cartridge. On the original, only Select moves that menu's cursor; here Up /
Down (d-pad or left stick) move it too. Then press Start.

## Building by hand
Needs Windows 10/11 x64, Visual Studio 2022+ Build Tools (*Desktop development with C++*), and
Python 3.8+. The optional *C++ Clang tools* component is used when installed; plain MSVC otherwise.

```
build.bat [Release|Debug]
```
This does what builder.exe does. It takes the ROM paths from `roms.txt` (lines like
`dd1=C:\path\file.nes`, written by the builder), or else the default file names above. Then it
recompiles each game to `gen\`, compiles in `build\`, and copies `DoubleDragonCollection.exe` +
`SDL2.dll` to this folder.

While you play, any code the recompiler had not reached runs on the built-in interpreter. It is
logged to `entries_found_ddN.txt`, and the next build folds those into `config\entries_ddN.txt`
and recompiles them too. `tools\builder\make_builder.bat` rebuilds builder.exe, and
`tools\make_icons.py` (needs Pillow) makes the icons from `res\ddcollection.png` and
`res\builder.png`. `tools\make_font.py` (needs Pillow) converts `res\double-dragon-ii-the-revenge-nes.otf`
into `src\pixfont_data.h`.

## Testing
`DoubleDragonCollection.exe --test --game=N --frames=N --press=Start@200+5,... --dump=F1,F2
[--ws=1] [--oc=N] [--rand=F] [--smooth=F] [--render=1920x1080] [--menu=Down,Return,...]
--out=prefix` runs headless. It writes screenshots, rendered shader images, menu images and a log.
`--launcher` / `--lmenu=...` / `--lxmenu=...` render the game selection screen, its settings menu
and its Extras menu. `--view=G,box|cart|manual[:LEAVESx100][@yaw,pitch,zoom][#]` (with
`--viewsize=WxH`) renders the 3D viewer to `<out>_view.bmp`.
`build\Release\dd_coretest.exe GAME ROM FRAMES` is a bare core check without the frontend.

## Layout
- `tools/recomp.py`: 6502 recompiler + generated interpreter (`--prefix ddN` per game)
- `src/games.c`: the three games (ROM names, art, checksums, recompiled tables)
- `src/rt.c`: dispatcher, I/O bus, interrupts, overclock, save states
- `src/ppu.c`, `src/apu.c`, `src/cart.c` (MMC1 + MMC3): NES hardware
- `src/widescreen.c`: 16:9 column tracking
- `src/dd1_wide.c`: Double Dragon's 16:9 extended view (runs the game's column builder)
- `src/dd23_wide.c`: Double Dragon II and III's 16:9 extended view (reads the level screens from ROM)
- `src/launcher.c`, `src/image.c`: game selection screen, picture loading (Windows Imaging Component), the pixel font
- `src/viewer.c`: the 3D box / cartridge / manual viewer (Extras); `tools/prepare_extras.py` and
  `tools/fbxfile.py` make its files
- `src/main.c`, `src/video.c`, `src/menu.c`, `src/config.c`, `src/input_map.c`: frontend
- `tools/builder/`: builder.exe source
- `third_party/SDL2`: SDL2 (zlib licence, see `third_party/SDL2/COPYING.txt`)

## Legal
Double Dragon and its box, cartridge label and manual artwork (the pictures in `extras/` and the
box art) belong to their owners. This is an unofficial fan project, not affiliated with them.
