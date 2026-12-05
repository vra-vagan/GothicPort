# GothicPort

An engine written from scratch for Gothic 1 and Gothic 2: Night of the Raven on iPhone and iPad, with a Mac
(Mac Catalyst) build that uses the original PC controls and interface. The Chronicles of Myrtana: Archolos is
supported through its script layer.

No game data is included. You need your own copy of the games (Steam or GOG) and import the game folder in the app.

## Status

Work in progress. The worlds, NPC routines, dialogues, fights, magic, inventory, trade, saves, sound, music and
videos run; many details are still missing or differ from the original.

## Building

Requirements: macOS with Xcode, CMake and [XcodeGen](https://github.com/yonaskolb/XcodeGen).

Host tools and tests:

    cmake -S . -B build/host -DCMAKE_BUILD_TYPE=Debug && cmake --build build/host -j
    ctest --test-dir build/host --output-on-failure

Tests that need real game data read the game folder from `GP_GAME_DIR_G2` and are skipped without it.

iOS Simulator:

    scripts/ios_build_sim.sh
    scripts/sim_install_data.sh booted /path/to/Gothic2

iPhone (set your Apple development team first):

    GP_TEAM=<team id> scripts/device_install.sh

Mac:

    scripts/mac_build.sh

Without `GP_*` environment variables the app opens its launcher, where games are imported and settings changed.

## Layout

- `engine/core` — portable C++20: archives, file formats, scripts, world, NPCs, game logic.
- `apple` — the iPhone, iPad and Mac app: Swift launcher, Objective-C++ Metal renderer and game interface
  (`apple/App` shared, `apple/Mac` only in the Mac app, `apple/Shaders` compiled at run time, `apple/project.yml`
  the XcodeGen spec).
- `tools/gptool` — command-line tool for inspecting game data.
- `tests` — host unit tests.
- `scripts` — build and install helpers.

## Legal

Gothic, Gothic II and their content belong to their respective owners; this project is not affiliated with them and
ships none of their files. The Bink format tables in `engine/core/src/bink_tables.cpp` come from FFmpeg's
`libavcodec` (LGPL 2.1 or later).

The source code is published for reading and for proposing changes; all rights are reserved. Pull requests are
welcome; by submitting one you grant the author the rights described in [LICENSE](LICENSE). Publishing copies or
builds elsewhere needs the author's permission.
