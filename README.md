# ChipLab

ChipLab is a standalone C++20 and Qt Widgets application for viewing, editing, validating, and testing classic Chip's Challenge version 2 level packs.

## Features

- Edit both map layers with a named tile palette, paint, fill, selection, copy/paste, and eyedropper tools.
- Zoom toward the pointer, pan the map, center the view, and toggle the cell grid.
- Undo and redo map, metadata, special-data, and pack-management changes.
- Browse, search, reorder, import, and export levels in a pack.
- Edit level metadata and special data for creatures, traps, and clone machines.
- Run structural diagnostics and advisory gameplay checks, with links to the affected level or map cell where possible.
- Apply selected bulk changes across levels and use recovery snapshots and backups.
- Test a level in a separate game process using a temporary copy of the pack.
- Use the `chiplab-diagnose` command-line program to inspect a pack without opening the GUI.

## Requirements

- CMake 3.24 or newer
- A C++20 compiler
- Qt 6.5 or newer, including Widgets and Test modules
- Ninja or another supported CMake generator (optional, but recommended)

## Build from source

Run these commands from the ChipLab repository root. Point `CMAKE_PREFIX_PATH` to your Qt installation when Qt is not already discoverable by CMake.

### Windows (PowerShell)

```powershell
cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH="C:/Qt/6.8.3/msvc2022_64"
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

Use the Qt kit that matches your compiler. For example, MinGW Qt must be paired with a MinGW toolchain.

### macOS and Linux

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

The editor executable and `chiplab-diagnose` utility are produced in the build directory (or its `Release` subdirectory for multi-configuration generators).

## Diagnose a level pack

```sh
chiplab-diagnose path/to/CHIPS.DAT
```

The command prints structural findings and advisory gameplay checks to standard output. Its exit status is nonzero when the pack cannot be read; reported diagnostics do not currently change the exit status.

## Test Play

Choose **Tools → Test Play Selected Level** (Ctrl+T) and select a compatible game executable when prompted. If a level contains multiple Chip starts, ChipLab asks which one to use. **Relaunch Test Play** (F5) reuses the previous choice while that start still exists. The game runs with a temporary copy of the current pack, so editor saves and normal game progress files are not used for the test session.

## Create a standalone package

Build ChipLab first, then run the packaging script for the operating system where the package will be used. Packaging requires the matching Qt deployment tool (`windeployqt`, `macdeployqt`, or `linuxdeployqt`).

Windows (PowerShell):

```powershell
./scripts/package-windows.ps1 -BuildDirectory build -QtBinDirectory "C:/Qt/6.8.3/msvc2022_64/bin" -OutputDirectory dist
```

macOS and Linux:

```sh
bash scripts/package-macos.sh build dist /path/to/Qt/bin
bash scripts/package-linux.sh build dist /path/to/Qt/bin
```

The scripts create a self-contained application package with the editor and diagnostics utility. Linux packaging also needs AppImage support and the dependencies noted by `linuxdeployqt`.

## Pack format support

ChipLab reads and writes classic version 2 packs. It preserves unknown optional fields when saving and supports editing trap links, clone links, and initial creature registrations. Text metadata is encoded as Windows-1252; characters that cannot be represented are rejected during validation. Alternative CCLXP2/Lynx pack formats are not currently supported.

Diagnostics distinguish structural errors from advisory gameplay observations. Gameplay checks cannot prove that a level is solvable. The map-detail field is preserved as metadata and is not treated as a ruleset identifier.

## Project layout

- `main.cpp`, `mainwindow.*`, `mapview.*`, and `tilecatalog.*` — application UI and map editor
- `pack.*` and `diagnose.cpp` — pack format, validation, and command-line diagnostics
- `assets/` and `resources.qrc` — application and tile artwork
- `tests/` — pack and tile-catalog tests
- `scripts/` — native packaging helpers
- `.github/workflows/` — standalone GitHub Actions build and package workflow

## License

ChipLab is distributed under the MIT License. See [LICENSE](LICENSE). Artwork and other bundled assets may have separate terms; see any notices distributed with those assets.
