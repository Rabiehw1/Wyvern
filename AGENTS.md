# Agent guidelines for Wyvern

## Project overview

Wyvern is a PlayStation 2 emulator and the PS2 emulator of Arcadia
(github.com/Rabiehw1/Arcadia), which installs it and starts games with it. It is a modified
version of PCSX2 (GPL-3.0-or-later), written in C and C++ with CMake and a Qt desktop interface.
Releases are built for Windows.

Emulation changes can have subtle timing, compatibility and performance effects. Keep behaviour
outside the intended fix as it is, avoid broad refactors of hardware emulation, and add or
update focused tests where practical. Mark code that couldn't be tested on real games with a
short comment that it needs proper testing.

## Rules

- **No Sony code, firmware or keys.** Never add a BIOS dump, keys, game images or other
  proprietary console or game data, and never copy, disassemble or decompile Sony firmware or
  use leaked SDKs. The Wyvern BIOS follows the same rules as OpenPS2BIOS (`bios/README.md`).
- **Licences.** Keep every existing copyright line and SPDX header (`PCSX2 Dev Team` stays as the
  copyright holder). New files carry `SPDX-FileCopyrightText: <year> Wyvern contributors` and
  `SPDX-License-Identifier: GPL-3.0+`. Keep `bios/LICENSE` with the BIOS.
- **Names.** The program is Wyvern everywhere. PCSX2, OpenPS2BIOS and other upstream projects
  are named only in licence headers, the credits (README, About, third-party licences) and
  vendored folders in `3rdparty/`. Links go to Wyvern's own repository, never to PCSX2's
  website, forums, wiki or Discord.
- **Arcadia.** Keep the Arcadia conventions working: `-config_path`, `-logs_path`, `wyvern.log`
  and `wyvern.prev.log`, `last-session.json`, `--list-settings` and the game menu
  (`wyvern/ImGui/FullscreenUI_GameMenu.cpp`, laid out as Arcadia's
  `docs/game-menu-and-settings.md` describes). After changing a setting in
  `wyvern/ImGui/FullscreenUI_Settings.cpp`, run `python3 tools/list_settings.py`.
- **Releases.** Every push to `master` publishes a release. Work on branches, and merge into
  `master` only when the owner says to.
- **PCSX2 itself.** Changes sent to PCSX2's own repository follow PCSX2's contribution rules,
  including its rules on AI tools. Nothing in this repository is sent there.

## Project structure

- `wyvern/` - Emulator core, including the EE, IOP, VUs, GS, SPU2, input,
  storage, networking, and hardware device implementations.
- `wyvern-qt/` - Qt desktop frontend, settings dialogs, debugger, game list,
  translations, and UI resources.
- `common/` - Shared utilities and platform abstraction used throughout the
  project.
- `wyvern-gsrunner/` - Standalone GS dump runner used for graphics testing and
  debugging.
- `tests/ctest/` - Unit tests. 
- `3rdparty/` - Vendored third-party dependencies. Avoid modifying these unless
  the task specifically requires updating or patching a dependency.
- `cmake/` and `CMakeLists.txt` - Build configuration, dependency discovery,
  and platform/compiler options.
- `bin/` - Runtime resources and files copied into packaged or development
  builds.
- `bios/` - The Wyvern BIOS source (MIT), built from OpenPS2BIOS. See `bios/README.md`.
- `tools/` and `updater/` - Developer tools (including `tools/list_settings.py`, which
  builds the settings catalogue) and the updater, which Wyvern doesn't use.


## Building and formatting

See "Building" in README.md, and `.github/workflows/wyvern-release.yml` for the
reference Windows build. Always use an
out-of-tree build when configuring with CMake.

### Windows

Install Visual Studio 2022 17.10 or later with the **Desktop development with
C++** workload, including the v143 MSVC and ATL tools and a Windows 10 or 11 SDK.

Extract the Windows dependency package into the repository root to create a
`deps/` directory. Open `Wyvern_qt.slnx` and set `wyvern-qt` as the startup project.

For Visual Studio 17.10 through 17.12, enable
**Tools > Options > Environment > Preview Features > Use Solution File
Persistence Model**. This option is enabled by default in 17.13 and later.

### Linux

Build the dependencies using the same script as the Linux CI release builds:

```sh
.github/workflows/scripts/linux/build-dependencies-qt.sh deps
```

Configure an out-of-tree Ninja build with Clang:

```sh
cmake -B build -GNinja \
  -DCMAKE_C_COMPILER=clang \
  -DCMAKE_CXX_COMPILER=clang++ \
  -DCMAKE_EXE_LINKER_FLAGS_INIT="-fuse-ld=lld" \
  -DCMAKE_MODULE_LINKER_FLAGS_INIT="-fuse-ld=lld" \
  -DCMAKE_SHARED_LINKER_FLAGS_INIT="-fuse-ld=lld" \
  -DCMAKE_PREFIX_PATH="$PWD/deps"
```

Add configuration options as needed:

- `-DCMAKE_BUILD_TYPE=Release`, `-DCMAKE_BUILD_TYPE=Devel`, or
  `-DCMAKE_BUILD_TYPE=Debug` to select the build type.
- `-DCMAKE_CXX_COMPILER_LAUNCHER=ccache` to use ccache.
- `-DCMAKE_INTERPROCEDURAL_OPTIMIZATION=ON` to enable link-time optimization.

Build and run Wyvern:

```sh
ninja -C build
build/bin/wyvern-qt
```

### macOS

Use `.github/workflows/scripts/macos/build-dependencies.sh` and the same CMake options;
release builds are made for Windows only.

### Formatting

Run `git clang-format HEAD~` to format changed sources using the
repository's `.clang-format`.
