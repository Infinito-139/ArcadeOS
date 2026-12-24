# ArcadeOS

Bare-metal ARM32 arcade emulation system for **Raspberry Pi 3 Model B**, built in C++ on top of [Circle](https://github.com/rsta2/circle) and powered by the full **`mame2003-plus`** libretro core.

Boots straight into a clean, **Pandora Box-style** game selector with no Linux OS overhead, no frameskip, persistent settings, automatic high-score saving, and PNG boxart/snap/title thumbnails.

## Features

- **Bare-metal `mame2003-plus` (ARM32):**
  - Full core built with `-O3 -mtune=cortex-a53 -funroll-loops`, NEON hard-float, and bare-metal **`SLJIT` ARM32 JIT** (16 MB RWX executable arena).
  - Native refresh-rate frame pacing with low-heat **`WFI` + `CUserTimer`** sleeping between frames (no frameskip, no forced VSync stalls) and authentic **4:3** arcade aspect ratio.
  - Tuned thermal management (**`75 °C / 72 °C`** hysteresis, overriding Circle's default `60 °C` throttle unless `socmaxtemp=` is explicitly set in `cmdline.txt`).
  - Filtered debug logging (`RETRO_LOG_DEBUG` dropped before formatting) to eliminate per-frame CPU overhead across the entire core.
  - Automatic disclaimer/warning skip and persistent **high-score (`hi/`) & NVRAM (`nvram/`)** saving.
- **Dedicated Multi-Core Video Pipeline (`ARM_ALLOW_MULTI_CORE`):**
  - **Core 0:** `mame2003-plus` emulation, audio, and input.
  - **Core 1:** asynchronous 4:3 scaling, aligned burst VRAM writes, video filtering (**`Raw`**, **`Sharp`**, **`Smooth`**, **`CRT`**), and in-phase VBlank page flipping (`SetVirtualOffset` → `WaitForVerticalSync`) via a 3-slot staging ring (with automatic 2/3-page VideoCore bounds guard).
  - **Cores 2 & 3:** cleanly parked (`WFI`) to minimize memory bus contention.
  - **ARM NEON** branchless horizontal filtering, vertical blending, and `crt-pi`-inspired scanlines + aperture-grille mask (all running at ~`10 ms` per frame @ `1000 MHz` on `1360x768`).
  - Shared VideoCore mailbox spinlock between Core 0 and Core 1 to eliminate cross-core property-tag races.
- **Audio:**
  - 48 kHz Stereo S16LE bare-metal output with selectable **HDMI** or **3.5mm Jack (PWM)** and mute toggle.
- **Pandora Box-Style Frontend (English US):**
  - Inspired by the official **MAME logo blue** palette (`#00ADEF`) with smooth vertical gradients, **rounded-corner panels and dialogs**, and crisp `2x`/`3x` scaled bitmap typography.
  - Fully responsive layout for **4:3**, **16:10**, and **16:9** displays (2-column split view on `>= 960px`, stacked compact view on `640x480`/`800x600`).
  - Boots instantaneously into **`GAMES`** using cached **`SD:/gamelist.cache`** (up to **512 games**, fast filename-only scan of `SD:/roms`), sorted alphabetically by real title with year, player count, manufacturer, and category.
  - **`Scan Games`** action in `SETTINGS` rescans `SD:/roms` on demand without rebooting (and runs automatically on first boot if no cache exists yet).
  - Embedded **6,290-game metadata database** generated from `mame2003-plus.xml`, `catver.ini`, and `src/drivers/*.c` (~362 KiB, instant binary search — no XML parsing at boot).
  - Built-in streaming **PNG thumbnail loader** (`RGB`, `RGBA`, indexed `PLTE+tRNS`, grayscale, gray+alpha) reusing ArcadeOS's freestanding RFC 1951 DEFLATE inflater — drop `Named_Boxarts`, `Named_Titles`, or `Named_Snaps` from [`libretro-thumbnails/MAME`](https://github.com/libretro-thumbnails/MAME) directly into `SD:/thumbnails/`.
  - Completely clean gameplay screen with quick **in-game overlays**:
    - Hold **`START` for 2 seconds:** **`GAME PAUSED`** menu (`RESUME`, `RESET`, `QUIT`) with live telemetry (`temp`, `MHz`, `FPS`, and `C:/B:` avg/peak frame times in `ms`).
    - Hold **`SELECT` for 2 seconds:** **`SERVICE MENU`** overlay (`DIP SWITCHES` via `TAB`, `SERVICE MENU` via `F2`, `RESUME`).
  - **`Restart System`** and clean **`Shutdown`** (`SAFE TO POWER OFF`, SD unmount, ACT LED off, multi-core `HaltAll()`) built directly into `SETTINGS`.
- **Controls & Persistence:**
  - Supports USB keyboard and up to 2 USB gamepads (with memory-barriered SPSC event queue and deadzone/hysteresis analog handling).
  - Unified arcade button standard with automatic per-game detection (Capcom 6-button Versus fighters vs. MK / KOF / general arcade).
  - Guided **Player 1 / Player 2 button remapping** and reset-to-default in `SETTINGS` (for controllers that do not match the default layout).
  - All audio, video filter, and controller settings persist automatically in `SD:/arcadeos.cfg`.

## Controls

### Menu Navigation
| Input | Action |
|---|---|
| `D-Pad / Analog / Arrows / WASD` | Move selection (`Left`/`Right` changes page) |
| `A` / `Enter` / `Space` | Launch game / change setting |
| `SELECT` | Open `SETTINGS` (from `GAMES`) |
| `B` / `Esc` / `Backspace` | Back to `GAMES` (or cancel remapping) |
| `Ctrl + Alt + Del` | Reboot (USB keyboard) |

### In-Game Default Layout
ArcadeOS automatically applies the matching button layout on top of `mame2003-plus`:

| Game Type | Top Row | Bottom Row | Shoulders |
|---|---|---|---|
| **Capcom 6-button Versus** (`cps1`/`cps2`/`cps3`) | `X` = LP, `Y` = MP | `A` = LK, `B` = MK | `L1` = HP, `R1` = HK |
| **MK / KOF / General Arcade** | `X` = HP / Btn 3, `Y` = HK / Btn 4 | `A` = LP / Btn 1, `B` = LK / Btn 2 | `L1` = Block / Btn 5, `R1` = Run / Btn 6 |

- **`SELECT`:** Insert coin (**hold 2s** to open **`SERVICE MENU`** for `DIP SWITCHES` / `SERVICE MENU`)
- **`START`:** Start game (**hold 2s** to open **`GAME PAUSED`** for `RESUME` / `RESET` / `QUIT`, saving high scores/NVRAM on exit)

## SD Card Layout

Format the SD card as **FAT32** and use the following layout:

```text
SD:/
├── bootcode.bin
├── start.elf
├── fixup.dat
├── config.txt                      # Copy from arcadeos/config.txt
├── kernel8-32.img                  # Built ArcadeOS kernel
├── arcadeos.cfg                    # Auto-created when settings are changed
├── gamelist.cache                  # Auto-created game list cache (instant boot)
├── roms/
│   ├── mk2.zip
│   ├── sf2ce.zip
│   └── kinst/
│       └── kinst.chd               # Place CHDs in roms/<game_name>/<file>.chd
├── thumbnails/                     # Optional: 1 PNG per game (Boxarts / Snaps / Titles)
│   ├── Mortal Kombat II (rev L3.1).png
│   └── mk2.png                     # Also accepts short ROM name
├── system/
│   └── mame2003-plus/
│       ├── hiscore.dat             # Auto-generated on first run
│       ├── samples/                # Place audio sample ZIP/WAV/FLAC files here
│       └── artwork/                # Optional artwork/bezels
└── saves/
    └── mame2003-plus/
        ├── hi/                     # Saved high scores
        ├── nvram/                  # Saved NVRAM
        ├── cfg/                    # Per-game core config
        └── diff/                   # CHD diff files (auto-created when needed)
```

> **Tip:** To download only `Named_Boxarts` from `libretro-thumbnails/MAME` without cloning the entire repository:
> ```bash
> git clone --filter=blob:none --no-checkout https://github.com/libretro-thumbnails/MAME.git mame-boxarts
> cd mame-boxarts
> git sparse-checkout init --cone
> git sparse-checkout set Named_Boxarts
> git checkout 98a416763471b2325914712aec42b9fe7cf5d37b
> ```

## Target Hardware

- **Raspberry Pi 3 Model B** (ARM32 / `arm_64bit=0`, nominal `1200 MHz`)
- Up to **2 USB gamepads** and/or **USB keyboard**
- **HDMI** or **3.5mm analog audio**
- Auto EDID resolution up to **1080p** (`4:3`, `16:10`, and `16:9` supported)

## Repository Structure

```text
ArcadeOS/
├── arcadeos/
│   ├── audio/              # HDMI / PWM 48 kHz S16LE audio manager (audiomanager.*)
│   ├── input/              # Lock-free SPSC input queue & action mapper
│   ├── menu/               # Pandora Box-style UI, game browser, settings & remapping
│   ├── metadata/           # Embedded 6,290-game DB & binary search lookup (gamedb.*)
│   ├── retro/              # Minimal libretro ABI, CRetroHost (in-game menus, WFI pacing), cores
│   ├── video/              # MAME blue palette, rounded UI & fonts, NEON blit, Core 1 worker, PNG loader
│   ├── configmanager.*     # Persistent SD:/arcadeos.cfg loader/saver
│   ├── inflate.*           # Freestanding RFC 1951 DEFLATE inflater (no heap)
│   ├── zipreader.*         # ZIP Central Directory parser, CRC-32 & STORE/DEFLATE extractor
│   ├── config.txt          # Raspberry Pi 3B ARM32 boot config (1200 MHz, max 1080p, hdmi_drive=2)
│   ├── kernel.*            # System bootstrap, SD/USB lifecycle & main loop
│   └── Makefile
├── patches/
│   └── mame2003-plus-arcadeos.patch   # Bare-metal ARM32 + SLJIT patch for mame2003-plus-libretro
├── tools/
│   └── gen_gamedb.py       # Generates arcadeos/metadata/gamedb_data.cpp from XML/catver/drivers
└── circle/                 # Circle bare-metal library (Git submodule)
```

## Building

Requires the `arm-none-eabi-gcc` toolchain, `make`, and `python3` (only needed when regenerating the game database).

### 1. Clone with submodules

```bash
git clone --recurse-submodules https://github.com/Infinito-139/ArcadeOS.git
cd ArcadeOS
```

### 2. Full build with `mame2003-plus` (recommended)

Place [`circle-stdlib`](https://github.com/smuehlst/circle-stdlib) and [`mame2003-plus-libretro`](https://github.com/libretro/mame2003-plus-libretro) alongside this repository:

1. **Enable multi-core in `circle-stdlib`** by adding `-DARM_ALLOW_MULTI_CORE` to both `circle-stdlib/Config.mk` and `circle-stdlib/libs/circle/Config.mk`, then build the Circle libraries (`libcircle.a`, `libsound.a`, `libusb.a`, `libinput.a`, `libfs.a`, `libsdcard.a`, `libfatfs.a`) for Raspberry Pi 3 (ARM32).
2. **Apply the ArcadeOS patch and build `mame2003-plus-libretro`:**

```bash
cd ../mame2003-plus-libretro
git apply ../ArcadeOS/patches/mame2003-plus-arcadeos.patch
make platform=arcadeos STATIC_LINKING=1 -j$(nproc)
```

3. **Build ArcadeOS:**

```bash
cd ../ArcadeOS/arcadeos
make clean && make MAME2003PLUS=1 -j$(nproc)
```

The output kernel image is `arcadeos/kernel8-32.img`.

### 3. Regenerating the Game Metadata Database (optional)

```bash
python3 tools/gen_gamedb.py \
    --xml ../mame2003-plus-libretro/metadata/mame2003-plus.xml \
    --catver ../mame2003-plus-libretro/metadata/catver.ini \
    --drivers ../mame2003-plus-libretro/src/drivers \
    --out arcadeos/metadata/gamedb_data.cpp
```

### 4. Lightweight build (without `mame2003-plus`)

```bash
cd circle
./configure -r 3 -p arm-none-eabi-
./makeall
make -C lib/sound
make -C addon/SDCard
make -C addon/fatfs
cd ../arcadeos
make
```

## License

This project statically links against [Circle](https://github.com/rsta2/circle) and is distributed under the **GNU General Public License v3.0** — see [LICENSE](LICENSE).
