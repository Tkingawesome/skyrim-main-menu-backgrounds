# Main Menu Backgrounds

A Skyrim Special Edition SKSE plugin that shows your own pictures behind the main menu, cycling through them as a slideshow. Press N to skip to the next picture.

## Requirements

- [SKSE64](https://skse.silverlock.org/)
- [Address Library for SKSE Plugins](https://www.nexusmods.com/skyrimspecialedition/mods/32444)
- Skyrim SE 1.5.97 or AE 1.6.x (VR is not supported)

## Install

Install the zip from the [releases page](../../releases) with your mod manager. Put pictures into the mod's `MainMenuBackgrounds` folder (`Data\MainMenuBackgrounds` in game). Pictures in subfolders are included too. PNG, JPG, BMP, TIFF, GIF and DDS all work; nothing needs converting.

With an empty folder the menu shows a picture with these instructions.

## Settings

`SKSE\Plugins\MainMenuBackgrounds.ini`

| Setting | Default | Meaning |
| --- | --- | --- |
| `fSecondsPerImage` | 8 | Seconds each picture stays on screen |
| `sOrder` | shuffle | `shuffle` or `name` (alphabetical) |
| `sFolder` | MainMenuBackgrounds | Picture folder, relative to Data or a full path |
| `bIncludeSubfolders` | 1 | 1 = also use pictures in subfolders, 0 = only the folder itself |
| `sFit` | fit | `fit` (black bars), `fill` (crop) or `stretch` |
| `iMaxHeight` | 2160 | Largest picture height in pixels |
| `sSkipKey` | N | Key that skips to the next picture: a key name (N, F5, PageDown, ...), a DirectInput scan code, or `none` |

## How it works

The mod replaces `meshes\interface\logo\logo.nif` and `logo01ae.nif`, the models the main menu shows behind its buttons (the Anniversary Edition uses `logo01ae.nif`; `logo.nif` also appears on the startup screen), with a flat panel that fills the screen. That panel uses one texture. While the main menu is open, the plugin decodes the next picture on a background thread with the Windows Imaging Component, uploads it to the GPU, and points the panel's texture at it. Closing the menu puts the original texture back and frees the pictures.

Because it replaces the logo model, the animated Skyrim logo is not shown. Other mods that replace `logo.nif` or `logo01ae.nif` conflict with this one. The startup screen shows a plain dark background.

The log is written to `Documents\My Games\Skyrim Special Edition\SKSE\MainMenuBackgrounds.log`.

## Building

Needs Visual Studio 2022, CMake 3.24+ and vcpkg (`VCPKG_ROOT` set).

```
git clone --recursive https://github.com/Tkingawesome/skyrim-main-menu-backgrounds
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT%/scripts/buildsystems/vcpkg.cmake -DVCPKG_TARGET_TRIPLET=x64-windows-static-md
cmake --build build --config Release
```

GitHub Actions builds every push and keeps a draft release for the version in `VERSION`.

## License

GPL-3.0-or-later, because it links [CommonLibSSE-NG](https://github.com/alandtse/CommonLibVR/tree/ng) (GPL-3.0-or-later).
