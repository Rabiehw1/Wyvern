# Wyvern

Wyvern is a PlayStation 2 emulator. It is the PS2 emulator of
[Arcadia](https://github.com/Rabiehw1/Arcadia), which installs it, keeps it up to date and starts
your games with it, and it also runs on its own.

Wyvern comes with its own PS2 BIOS, so it needs no files from Sony to start a game. It contains
no Sony code, firmware or keys.

## Getting it

- **With Arcadia:** open **Settings**, choose **PlayStation 2** and press **Install**. Arcadia
  downloads the latest release from this repository and updates it from there.
- **On its own:** download `wyvern-<version>-windows-x86_64.zip` from the
  [releases page](https://github.com/Rabiehw1/Wyvern/releases), unzip it anywhere and run
  `wyvern.exe`.

Wyvern needs 64-bit Windows 10 or 11, a processor with SSE4.1 (AVX2 is faster), and a graphics
card with Direct3D 11, Direct3D 12 or Vulkan. Wyvern doesn't check for updates itself; Arcadia
does that, or you can download a new release.

## BIOS

Wyvern starts games with the **Wyvern BIOS**, which ships in `resources/bios`. It is built from
OpenPS2BIOS (see Credits) and has no Sony code. It boots PS2 discs but has no system menu, memory
card browser or clock settings, and it doesn't play PS1 discs, audio CDs or DVD video. Some games
don't start with it yet.

If you own a PS2, you can dump its BIOS and put the file in Wyvern's `bios` folder (**Tools →
Open Data Directory**). Wyvern always prefers a dump of your own console to its built-in BIOS.
Don't use a BIOS from a console you don't own.

## Games

Wyvern plays PS2 disc images: `.iso`, `.bin`/`.cue`, `.chd`, `.cso`, `.zso`, `.gz`, `.mdf` and
`.elf` programs. Dump the discs you own; Wyvern doesn't download games.

A CUE can reference one sibling BIN data track starting at index 01, 00:00:00. For multi-track
discs use a CHD. The bundled BIOS keeps its writable NVRAM and MEC files in the data folder.

Open **Settings → Game Properties** during a game for patches, cheats and per-game overrides.
Enable **Show Advanced Settings** for the Game Fixes page. These properties also work when
Arcadia launches a game that isn't in Wyvern's own game list.

## Windows game opening

Arcadia plays four seconds of Power On followed by the five-second Wyvern opening
in the game window. A direct interactive command-line game launch plays only the
Wyvern opening. Opening settings or starting without a game skips both videos.

Release the launch button, then press **Start**, **A** or **Escape** to skip.
The game can initialize during playback. It receives control after the sound
stops and the buttons are released. The emulator writes timing events to
`startup.log` in the logs folder.

The Windows package includes `data/arcadia-startup-v1` and `data/wyvern.mp4`.
With the console clip missing, Arcadia's Power On plays on its own. If the
delegated movie is missing or decoding fails, startup continues without it.

## The game menu

In a game, press the controller's **Guide** button or **Escape** to open the Arcadia game menu.
The game pauses behind it. It has the same tiles in the same order as every Arcadia emulator:

| | |
|---|---|
| Resume game | |
| Save state | Load state |
| Controllers | Settings |
| Change disc | Screenshot |
| Restart game | Manage saves |
| Return to library (or Quit Wyvern) | |

- **Save state** saves to the current slot (1 to 10); **Load state** lists the slots with their
  dates.
- **Controllers** and **Settings** open Wyvern's full-screen settings, which hold every setting
  and work with a controller. B, Guide or Escape returns to the menu.
- **Manage saves** lists this game's save states; A, then A again, deletes one. Memory card saves
  stay on the memory card.
- **Return to library** closes the game. When Arcadia started Wyvern, that returns you to
  Arcadia's library; otherwise the tile reads **Quit Wyvern**.

Move with the D-pad, the left stick, the arrow keys or the mouse; A or Enter chooses; B, Guide or
Escape goes back a page or closes the menu.

## Controllers

Controller 1 works with the keyboard and with the first game controller from the first start.
On an Xbox controller, A is Cross, B is Circle, X is Square, Y is Triangle, Back is Select and
the triggers are L2 and R2; Guide opens the game menu. Change bindings in **Controllers**, in the
game menu or the main window's settings. Arcadia's **Remap buttons** changes them too.

## Settings and folders

Wyvern keeps its settings in `inis/Wyvern.ini` in its data folder, with saves, memory cards and
screenshots beside it:

- **Started by Arcadia:** the console's data folder that Arcadia passes
  (`consoles\ps2\data` in Arcadia's folder), with logs in `consoles\ps2\logs`.
- **On its own:** `Documents\Wyvern` on Windows, or a `portable.txt` beside `wyvern.exe` keeps
  everything in Wyvern's own folder.

## Command line

Arcadia starts Wyvern with `-config_path <data folder> -logs_path <logs folder> <game>`.

| Option | What it does |
|---|---|
| `-config_path <folder>` | Keeps settings and saves directly in this folder. With a game named, Wyvern plays it without its main window and exits when the game closes. |
| `-logs_path <folder>` | Writes `wyvern.log` (the previous run's log is kept as `wyvern.prev.log`) and `last-session.json` here. |
| `--list-settings` | Prints every setting as JSON (the catalogue Arcadia shows) and exits. |
| `-fullscreen`, `-nofullscreen` | Starts the game in full screen, or in a window. |
| `-batch`, `-nogui` | Exits when the game closes; `-nogui` also hides the main window. |
| `-bios` | Starts the BIOS with no disc. |
| `-state <slot>`, `-statefile <file>` | Loads a save state when the game starts. |
| `-help` | Lists every option. |

`last-session.json` records each run for Arcadia: its version, process id, start and end
times, the game, and whether it is `running`, `exited` or `failed`, with the reason.

## Building

Wyvern builds with CMake. The release build (`.github/workflows/wyvern-release.yml`) is the
reference:

1. Build the dependencies once with `.github/workflows/scripts/windows/build-dependencies.bat`
   (Windows) or `.github/workflows/scripts/linux/build-dependencies-qt.sh deps` (Linux).
2. Configure and build out of tree:

   ```
   cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=<deps> -DWYVERN_EXE_NAME=wyvern
   cmake --build build
   ```

3. Build the Wyvern BIOS (`make -C bios`, see `bios/README.md`) and copy
   `bios/build/WyvernBIOS.bin` to `bin/resources/bios/wyvern-bios.bin`.

After changing a setting in `wyvern/ImGui/FullscreenUI_Settings.cpp`, run
`python3 tools/list_settings.py` to update the settings catalogue; the release build checks it.

## Releases

Every push to `master` is a release, tagged `v<series>.<n>` (the series is in
`.github/release-series`). Each release has the Windows package and a `manifest.json` with its
size and SHA-256, which Arcadia checks before it installs anything. Pushes to other branches
build and test the same package without publishing it.

## Licence

Wyvern is free software under the GNU General Public License, version 3 or (at your option)
any later version; see `COPYING.GPLv3`. The Wyvern BIOS is under the MIT licence; see
`bios/LICENSE`. Third-party licences are listed in `bin/docs/ThirdPartyLicenses.html`, also
under **Help → About**.

Wyvern is a modified version of PCSX2. Its changes, made from December 2026, are recorded in
this repository's history; the original copyright notices in each file are kept.

PlayStation 2 and PS2 are registered trademarks of Sony Interactive Entertainment. Wyvern is not
affiliated with Sony Interactive Entertainment.

## Credits

- **[PCSX2](https://github.com/PCSX2/pcsx2)**, copyright the PCSX2 Dev Team (GPL-3.0-or-later):
  Wyvern is built on PCSX2's emulator.
- **[OpenPS2BIOS](https://github.com/TamaribaEmu/OpenPS2BIOS)**, copyright Tamariba Devs (MIT):
  the Wyvern BIOS is built from it.
- **[PCSX2 patches](https://github.com/PCSX2/pcsx2_patches)**: the game patches in each release.
- The libraries listed in `bin/docs/ThirdPartyLicenses.html`.
