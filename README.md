# WIIUpout — Nintendo Wii U (Aroma)

**English** | [Polski](README.pl.md)

[![Release](https://img.shields.io/github/v/release/multicolor-rgb/WIIUPout?style=flat-square)](https://github.com/multicolor-rgb/WIIUPout/releases/latest)
[![Platform](https://img.shields.io/badge/platform-Nintendo%20Wii%20U%20(Aroma)-ff8a1f?style=flat-square)](#installation)
[![Format](https://img.shields.io/badge/package-WUHB-3fd6ff?style=flat-square)](#installation)
[![Project site](https://img.shields.io/badge/site-GitHub%20Pages-3fd6ff?style=flat-square)](https://multicolor-rgb.github.io/WIIUPout/)

A native Nintendo Wii U port of [`phoboslab/wipeout-rewrite`](https://github.com/phoboslab/wipeout-rewrite),
packaged as `WIIUpout.wuhb` for Aroma. **Port author: gramodrana.**
Based on wipeout-rewrite by **Dominic Szablewski (phoboslab)**, upstream commit
[`b425ecb`](https://github.com/phoboslab/wipeout-rewrite/commit/b425ecb3b3250e4fdcb4462b72c3fb9679a1eb59).

| Title screen | Race (Polish UI) | Race with visible ship |
|---|---|---|
| ![Title screen](docs/assets/screenshots/01_title.webp) | ![Race with Polish HUD](docs/assets/screenshots/07_race_pl.webp) | ![External race camera with the AG Systems ship on track](docs/assets/screenshots/11_race_ship.webp) |

More screenshots, including the menu ship model and the new options pages: [project site](https://multicolor-rgb.github.io/WIIUPout/#screenshots) · [Polish version](README.pl.md).

## Installation

You need a Wii U with [Aroma](https://aroma.foryour.cafe/) and an SD card. The
prebuilt package already contains the game data — no extra files are needed.

1. Download `WIIUpout.wuhb` (148 MB) from the
   [latest release](https://github.com/multicolor-rgb/WIIUPout/releases/latest)
   and check it against `SHA256SUMS.txt`.
2. Copy it to the SD card (FAT32):

   ```
   /wiiu/apps/WIIUpout/WIIUpout.wuhb
   ```

3. Launch **WIIUpout** from the Aroma Wii U Menu / Homebrew Launcher. Use
   **QUIT** in the main menu to return to Aroma.

Saves and settings live in `sd:/wiiu/apps/WIIUpout/saves/`. On first launch,
files from the older `sd:/wiiu/apps/wipeout/saves/` folder are copied
automatically if they are missing in the new location; the old saves are left
untouched. `wiiu_settings.dat` (port options) sits next to `save.dat` (records).

## What is in the package

- `WIIUpout.wuhb` — ready-to-run application with the game data
  (`content/wipeout/`), icon, TV/DRC splash screens and metadata embedded.
- `Makefile` — build with `devkitPPC` + `wut` + SDL2 for Wii U; the final step
  uses `wuhbtool`.
- `wipeout-rewrite/` — game sources; the Wii U backend is
  `wipeout-rewrite/src/platform_wiiu.c` and `platform_wiiu.h`.
- `content/wipeout/` — game data and the WIIUpout title art
  (`content/wipeout/wiiupout/wiptitle.rgba`). Not included in git; see
  [Building](#building).
- `assets/` — icon and TV/DRC splash screens.
- `deploy.sh` — FTP upload with `curl -T`.
- `img/` — source art for the icon (`ikona.jpeg`) and boot screens (`boot.jpeg`).
- `tools/make_assets.py` — builds the icon, splash screens and title art from `img/`.
- `docs/` — bilingual GitHub Pages site (EN at `/`, PL at `/pl/`).

## Wii U features

### TV and GamePad screens

In pause (`DISPLAY`) and in the main menu (`OPTIONS > DISPLAY`) you can choose:

| SCREEN MODE | TV | GamePad |
|---|---|---|
| `MIRROR` | full picture | full picture |
| `CLEAN TV` | clean scene | full HUD |
| `CLEAN PAD` | full HUD | clean scene |
| `GAMEPAD ONLY` | disabled | full picture |
| `TV ONLY` | full picture | disabled |

- `CLEAN` means the 3D scene without the HUD, FPS counter or "DEMO MODE" label.
- During pause and results screens the menu is shown on both active screens, but
  the HUD is gone, so `CLEAN TV` stays clean in pause as well.
- `GAMEPAD ONLY` turns the TV output off and `TV ONLY` turns the GamePad screen
  off.
- In `CLEAN` mode the scene is copied to the second buffer right after the 3D
  pass, before the HUD; the 3D scene is never rendered twice.
- Output is presented through two SDL Wii U targets (`SDL_WINDOW_WIIU_TV_ONLY`,
  `SDL_WINDOW_WIIU_GAMEPAD_ONLY`, `SDL_WINDOW_WIIU_PREVENT_SWAP`) with exactly
  one `GX2SwapScanBuffers()` per frame.

### Resolution and detail

In `DISPLAY` (pause and main menu):

- `RENDER RESOLUTION`: `320X180`, `400X225` (default), `480X270`, `640X360`,
  `800X450` (experimental).
- `DETAILS`: `LOW`, `MEDIUM`, `HIGH` (default).

The resolution applies to in-game rendering; the image is then scaled to the
native Wii U TV mode. A change takes effect on the next frame, without a
restart. HUD and menus use the logical 400×225 layout and scale proportionally,
so they do not shrink at higher resolutions.

`AUTO RESOLUTION` (default `OFF`) treats the selected resolution as a maximum
and steps down by one level when the average frame time exceeds about 26 ms,
then steps back up when it stays below about 17.5 ms. Because the streaming
textures are already max-sized, changes apply on the fly without a restart or
audio interruption.

`DETAILS` changes only the graphics layer (physics, collisions, AI and weapons
are unchanged):

- `HIGH` — current image, full far plane and all effects.
- `MEDIUM` — shorter draw distance, half the particles.
- `LOW` — shorter draw distance, no particles and no ship shadows.

640×360 has 2.56× more pixels than 400×225, and 800×450 has 4× more, so the
higher settings are a deliberate quality/FPS trade-off on the Espresso.

### Performance mode

`PERFORMANCE MODE` (`OFF` / `ON`, first entry on the `DISPLAY` page) is a
TV-only preset. When enabled it forces the full frame onto the TV, turns the
GamePad screen off and removes all per-frame second-screen work: no clean-scene
snapshot is copied and no mirror copy is made. The GamePad can still be used as
a controller (sticks, buttons, gyro and rumble). Performance mode does not
lower the resolution or details; the saved `SCREEN MODE` is left untouched and
comes back when the preset is switched off.

Even outside performance mode, the clean-scene copy is only made in `CLEAN TV`
/ `CLEAN PAD` and is skipped while a pause/results menu overlay is active, and
a mirrored second FULL output is fed directly from the locked primary buffer
instead of first copying the whole frame.

### Settings and texture changes without menu hitches

- Option toggles only update the in-memory settings and queue a snapshot. A
  low-priority SDL thread writes `wiiu_settings.dat`; background and exit wait
  for that queue only after audio and rendering are stopped. No menu input,
  pause transition or scene change blocks on SD card I/O.
- Streaming textures are allocated once at the maximum size (800×450).
  Resolution changes only alter the logical render size and presented
  sub-rect, so they take effect on the next frame in the menu and pause without
  allocating/destroying GPU textures or interrupting audio. Output layout is
  latched per frame, and TV/GamePad enable calls run only on actual changes,
  plus a re-assert after init and HOME return.

### Gyro steering

In pause (`GYRO`) and in the main menu (`OPTIONS > GYRO`):

- `GYRO STEERING`: `OFF`, `HYBRID` (stick + gyro), `GYRO ONLY`.
- `SENSITIVITY`: 1–5.
- `INVERT AXIS`: `OFF` / `ON` (tilt direction).
- `RECENTER GYRO`: resets the neutral position.

Gyro steering uses the GamePad (VPAD) and is active only during a race; menus
and pause ignore it. The neutral position is captured at race start, on resume
and after pressing **L3**. The GamePad is read directly through `VPADRead`
(buttons, sticks and gyro from one sample queue), while the Pro Controller /
Classic Controller are handled through SDL.

### GamePad rumble

`OPTIONS` and the pause menu have a `VIBRATION` toggle (`OFF` / `ON`). It is off
by default; enabling it fires one short confirmation pulse. The setting is
stored in `wiiu_settings.dat`.

Rumble is handled only by the GamePad motor (`VPADControlMotor` /
`VPADStopMotor`); the Pro Controller and Classic Controller have no rumble.
With the option on, short pulses appear on:

- wall or floor impacts (strength depends on speed),
- collisions with other ships,
- mine, missile or projectile hits,
- electric damage (repeated light pulses plus a stronger one on hit).

Shields block hits and rumble. Vibration stops immediately when the option is
turned off, on pause, race end, scene change and when the app goes to the
background.

### GamePad touch, auto throttle and screenshots

- **`TOUCH CONTROLS`** (under `OPTIONS > GAMEPAD` and in pause, off by
  default) enables GamePad touchscreen gestures: swipe left/right/up/down to
  navigate menus, tap to confirm/select, and long-press (~0.55 s) to go back.
  Touch is ignored while actively piloting, so it never interferes with a race.
- **`AUTO THROTTLE`** (off by default) keeps full thrust applied during a race;
  steering and airbrakes are unchanged.
- **`SCREENSHOT`** (in the pause menu) saves the current frame as a 24-bit BMP
  under `sd:/wiiu/apps/WIIUpout/saves/screenshots/` (`shot_000.bmp`,
  `shot_001.bmp`, …). The file is written at the end of the current frame; a
  short rumble pulse confirms it when vibration is enabled.

### Polish language

The game has an optional Polish interface. The `LANGUAGE` switch
(`ENGLISH` / `POLSKI`) is the first entry in `OPTIONS` and applies instantly,
without a restart. English is active by default.

- All UI text is translated: main menu, options, controls, pause, results, HUD,
  title screen and the `DISPLAY` / `GYRO` pages.
- Unchanged: team, pilot, class and track names, credits and the intro (its
  captions are baked into the video).
- Strings come from `wipeout-rewrite/src/wipeout/i18n.h/.c` (EN/PL table). The
  `drfonts` font only has `A–Z`, `0–9`, `:` and `.`, so the Polish capitals
  `Ą Ć Ę Ł Ń Ó Ś Ź Ż` are added by a separate atlas, `font_pl.h` (generated by
  `tools/make_pl_font.py`). In English mode the original font is used unchanged.
- The font has no `?` or `!` glyphs, so the strings contain neither.
- On Wii U the title screen shows `NACIŚNIJ A` in Polish mode.

### Saves and migration

- WIIUpout settings (screens, resolution, details, gyro, language, vibration,
  performance mode, auto resolution, auto throttle, touch controls) live in a
  separate `wiiu_settings.dat`; the progress and records file `save.dat` keeps
  its old layout. `wiiu_settings.dat` is format version 5; versions 1–4 are
  migrated on first launch without losing settings (for version 1 the language
  becomes `ENGLISH`; vibration is `OFF` in v1/v2; performance mode is `OFF` in
  migrations from before v4; the new v5 options are `OFF`).
- New save folder: `fs:/vol/external01/wiiu/apps/WIIUpout/saves/` (logical
  `sd:/wiiu/apps/WIIUpout/saves/`).
- On first launch, files from the old
  `fs:/vol/external01/wiiu/apps/wipeout/saves/` are copied to the new location
  if they are missing there. Old saves are not removed.

## Port architecture

### Video

`render_software` is fed as a streaming texture to the GX2 renderer from SDL2
for Wii U:

- Default framebuffer: **400×225** (16:9), format **`SDL_PIXELFORMAT_RGBA8888`**
  (on big-endian Wii U the memory byte order is R, G, B, A, matching `rgba_t`).
- Output: the current Wii U TV mode (480p / 720p / 1080p) — the GX2 scaler
  enlarges the image with linear filtering; the GamePad has its own 854×480
  target.
- 16:9 is preserved with letterbox/pillarbox on every output.
- The CPU buffer is cleaned with `DCFlushRange()` before GX2 presentation.
- Vsync is off (`SDL_RENDERER_ACCELERATED` without
  `SDL_RENDERER_PRESENTVSYNC`) so slow frames are not quantised by waiting for
  60 Hz to 30/20/15 fps.

In `render_software.c`:

- Flat triangles with an opaque vertex colour have a fast path with integer
  colour modulation and blending. Its pixel loop is specialized for depth
  test/write and blend mode combinations, so those state checks are not
  repeated per pixel.
- Depth is a 16-bit fixed-point buffer cleared with `memset`; the fast path
  interpolates depth as 16.15 integer fixed point and never touches floats for
  the depth test.
- Perspective-correct UV uses the Espresso `fres` reciprocal estimate plus
  one Newton-Raphson step instead of a full `fdiv` per visible pixel. Exact
  `q == 1` stays exactly 1 so pixel-aligned 2D textures do not shift.
- 2D HUD/menu sprites — flat and coloured/Gouraud — use an affine fast path
  with no depth or reciprocal.
- On Wii U the sky is drawn after opaque geometry and only into pixels whose
  depth is still at the clear value, avoiding sky shading/writes under the
  track and objects.
- Triangles whose vertices are all in front of the near plane skip the
  `clip_near()` copy; triangles entirely outside the clip-space planes are
  rejected before the perspective divide and sorting.
- The sorting key is precomputed per triangle.
- The draw distance (`far_plane`) is configurable at runtime through `DETAILS`.
- Long end-credits headers are scaled down automatically to fit the buffer.

### Big-endian / PowerPC

- TIM/CMP textures, `.prm/.trv/.trf/.trs/.ttf` geometry, track sections and QOA
  headers are read through explicit `get_*_le` / `get_*` functions (the endianness
  depends on the data format) instead of casting file structs.
- Framebuffer/texture: `RGBA8888` (R,G,B,A in memory), not the `ABGR8888` used
  on little-endian platforms.
- The WIIUpout title art is generated as raw RGBA (`wiptitle.rgba`) and copied
  into the game texture.
- Audio: the engine mixes `float`; the Wii U backend converts samples to
  `AUDIO_S16MSB` (LPCM16 big-endian) as required by AX.
- `save.dat` is native to PowerPC (the same struct layout on write and read) and
  is not compatible with PC save files.

### Paths

`wut` mounts the SD card as `fs:/vol/external01`, so logical
`sd:/wiiu/apps/WIIUpout/...` paths are realised as
`fs:/vol/external01/wiiu/apps/WIIUpout/...`. Do not call `mkdir()` or `stat()`
directly on `sd:` — `wut`/newlib has no `sd` device and some wrappers
(including `mkdir`) index `devoptab_list[-1]`, which crashes on the console and
in Cemu.

Game data (`name` starts with `wipeout/...`):

1. `fs:/vol/content/wipeout/...` (embedded in the WUHB),
2. `fs:/vol/external01/wiiu/apps/wipeout/wipeout/...` (logical
   `sd:/wiiu/apps/wipeout/wipeout/...`).

Saves: `fs:/vol/external01/wiiu/apps/WIIUpout/saves/` (logical
`sd:/wiiu/apps/WIIUpout/saves/`). The directory is created at start-up.

### Intro and title screen

The Wii U build starts directly on the WIIUpout title screen ("WIIUpout / port
by gramodrana"). The optional MPEG intro (`pl_mpeg`) was unstable on the
32-bit big-endian Espresso; the rest of the game — menus, races, HUD and sound —
works correctly.

## Controls

GamePad (directly through VPAD) and Wii U Pro Controller / Classic Controller
(through the raw SDL2 joystick API):

| Button | Action |
|---|---|
| Left stick / D-pad ← → | steering (analog on the stick) |
| D-pad / left stick ↑ ↓ | menu navigation |
| A or ZR | thrust |
| B or X | weapon (B also goes back in menus) |
| ZL or L | left airbrake |
| R | right airbrake |
| Plus | start / pause / confirm |
| Minus | change camera (Y) / back in menus (Select) |
| L3 (press left stick) | recenter gyro |

Quitting the game: main menu → `QUIT` (returns to the Wii U / Aroma menu).
Home/ProcUI is handled by the SDL2 video driver: in the background the app does
not render, pauses audio and waits to return or to be closed.

## Audio

- SDL2 Wii U / AX: 44 100 Hz, stereo, `AUDIO_S16MSB`, 2048-frame buffer
  (about 46 ms), double/triple buffering on the AX driver side.
- The game mixer runs on the SDL2 audio thread; float → S16MSB conversion
  happens in `platform_audio_callback()`.
- Audio is paused in the background and resumed when returning to the
  foreground.

## Building

You need devkitPro with `devkitPPC`, `wut`, `wiiu-portlibs` (SDL2 2.28/2.32
with Wii U flags) and the `elf2rpl`/`wuhbtool` tools:

```sh
export DEVKITPRO=/opt/devkitpro
make -j4
```

or without exporting:

```sh
make DEVKITPRO=/opt/devkitpro -j4
```

Result: `WIIUpout.wuhb`.

The repository does not ship the game data. To build a WUHB with data, put your
own copy of the wipEout data (PSX NTSC + PC common models, as expected by
wipeout-rewrite) into `content/wipeout/`; the included
`content/wipeout/game_data_goes_here.txt` explains the layout. The release WUHB
is built this way.

Icon, splash screens and title art are built from the source images in `img/` by:

```sh
python3 tools/make_assets.py
```

The Polish glyph atlas (`wipeout-rewrite/src/wipeout/font_pl.h`) is already
included in the sources. You can recreate it or generate a preview with:

```sh
python3 tools/make_pl_font.py
python3 tools/make_pl_font.py --preview /tmp/pl_font.png
```

## Deployment

```sh
./deploy.sh <WIIU_IP> [PORT]
# e.g.
./deploy.sh 192.168.1.50 50000
```

The script uses `curl -T` and uploads the file to
`/wiiu/apps/WIIUpout/WIIUpout.wuhb` on the Wii U SD card. The default port is
`50000` (FTPiiU Everywhere); pass a different one as the second argument or via
`FTPIIU_PORT`. After uploading, launch **WIIUpout** from the Aroma menu. Old
saves from `/wiiu/apps/wipeout/saves/` are copied automatically on first launch.

## What changed compared to upstream

Base: `phoboslab/wipeout-rewrite` at `b425ecb` — 21 upstream files modified
(+864 / −171 lines) and 2 133 lines of new Wii U sources
(`platform_wiiu.c/.h`, `wiiu_options.c/.h`, `i18n.c/.h`, `font_pl.h`).
A detailed, illustrated list is on the [project site](https://multicolor-rgb.github.io/WIIUPout/#changes).

- **New Wii U platform backend** (`platform_wiiu.c/.h`): SDL2 GX2 video and AX
  audio, direct VPAD reads for the GamePad (buttons, sticks, gyro, rumble),
  SDL joystick for Pro/Classic controllers, ProcUI background handling.
- **Big-endian fixes**: explicit little-endian readers for TIM/CMP, geometry,
  track sections and QOA headers; `RGBA8888` framebuffer; float → `S16MSB`
  audio conversion; native PowerPC `save.dat`.
- **Dual-screen modes**: MIRROR, CLEAN TV, CLEAN PAD, GAMEPAD ONLY, TV ONLY;
  single 3D pass with buffer copy for the clean output; one
  `GX2SwapScanBuffers()` per frame.
- **Renderer and video options**: streamed software renderer, vsync off,
  runtime resolution (320×180 … 800×450), DETAILS LOW/MEDIUM/HIGH, renderer
  fast paths and clip-space culling; specialized flat-span loops, 16-bit
  fixed-point depth, `fres`-based reciprocal, affine 2D blits and a late
  depth-clear-only sky pass.
- **Performance mode and second-screen overhead**: TV-only preset that skips
  clean-frame snapshots and mirror copies; clean snapshots are only taken in
  CLEAN modes outside overlays and mirrored output reads the locked buffer
  directly. Streaming textures stay at max size so resolution changes apply
  immediately without reallocating them, and settings are written by a
  background thread instead of blocking menu/pause transitions.
- **Gyro steering**: OFF / HYBRID / GYRO ONLY, sensitivity, axis inversion,
  recenter on L3.
- **GamePad rumble**: optional vibration for impacts, collisions, weapons and
  electric damage.
- **Polish localisation**: EN/PL string table, `font_pl.h` glyph atlas,
  translated menus, HUD, title screen and options pages.
- **New options and pause pages**: LANGUAGE, DISPLAY, GYRO, GAMEPAD, VIBRATION,
  SCREENSHOT.
- **GamePad touch, auto throttle, auto resolution and screenshots**: touchscreen
  menu gestures, automatic thrust during races, dynamic resolution drops below
  the selected maximum, and BMP frame capture to the SD card.
- **Settings and saves**: `wiiu_settings.dat` v5 with v1–v4 migration, new
  save folder and one-time copy of old saves.
- **Title screen and intro**: custom WIIUpout title art; MPEG intro skipped on
  Wii U because `pl_mpeg` was unstable on Espresso.
- **Build, packaging and tools**: top-level `Makefile`, `wuhbtool` WUHB
  packaging, `tools/make_assets.py`, `tools/make_pl_font.py`, `deploy.sh`.
- **Documentation**: bilingual README and bilingual GitHub Pages site with
  screenshots.

## Credits and license

- **Wii U port:** gramodrana — port author (`APP_AUTHOR` in the Makefile, title
  screen credit).
- **Based on:** [wipeout-rewrite](https://github.com/phoboslab/wipeout-rewrite)
  by **Dominic Szablewski (phoboslab)**, commit `b425ecb`.
- **Original game:** wipEout (1995), published by Psygnosis. Names, teams,
  tracks, music and art belong to their respective rights holders.
- **Repository / release maintenance:** multicolor-rgb.

Upstream wipeout-rewrite ships **without a license** and explicitly forbids
commercial use. WIIUpout is a free, non-commercial fan port and adds no new
license to the upstream code. The game data is not part of the repository; the
data embedded in the release WUHB remains the property of its owners. wipEout
is a trademark of its respective owner; this project is not affiliated with or
endorsed by Sony, Psygnosis or Nintendo.

## Links

- Project site (EN): https://multicolor-rgb.github.io/WIIUPout/
- Project site (PL): https://multicolor-rgb.github.io/WIIUPout/pl/
- Releases: https://github.com/multicolor-rgb/WIIUPout/releases
- Upstream: https://github.com/phoboslab/wipeout-rewrite
