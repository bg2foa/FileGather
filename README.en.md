# 文件归集器 (FileGather)

[简体中文](README.md) | [English](README.en.md) | [Español](README.es.md) | [Português](README.pt.md) | [Français](README.fr.md) | [Deutsch](README.de.md) | [日本語](README.ja.md) | [한국어](README.ko.md)

[![Version](https://img.shields.io/badge/version-0.2.2-blue.svg)](https://github.com/bg2foa/FileGather/releases)
[![Platform](https://img.shields.io/badge/platform-Windows%20x64%20%2F%20x86-lightgrey.svg)](#)
[![Language](https://img.shields.io/badge/language-C%2B%2B17-00599C.svg)](#)
[![License](https://img.shields.io/badge/license-GPL--3.0-blue.svg)](LICENSE)

**FileGather (文件归集器)** is a minimalist Windows file-gathering utility designed in a clean flat black, white, and blue visual style. Built with native C++17 and Win32 APIs as a statically linked executable with zero external runtime dependencies, it provides an intuitive dual-pane GUI, a scriptable CLI, and full ten-language localization (Simplified Chinese, Traditional Chinese, English, French, German, Japanese, Korean, Portuguese, Russian, and Spanish).

---

## Key Features

- **USB Phone Storage Support (MTP / WPD)**: When a phone is connected to Windows via USB (Android MTP File Transfer mode, iPhone portable storage, or USB Mass Storage), both the left **Source Folder** pane and right **Target Folder** pane can select, browse, create folders in, and transfer files to or from phone storage (`mtp://<PhoneName>/<StorageName>/...`). Supports live USB device arrival/removal detection as well as direct `mtp://` paths in CLI commands.
- **Same-Type File Gathering**: Collect files matching selected categories or custom extensions from a source folder (recursively including subfolders, or current folder only) into a target folder via **Move** or **Copy** (source and target folders may be the same).
- **Unified File Type and Extension Rules**: Checkbox-based predefined categories (Images, Videos, Audio, Documents, Archives, Installers, Code and Config, All Files) with fixed definitions, plus an optional **Other** checkbox and custom extension input (with unified `e.g. .jpg, .png (comma-separated)` placeholder; allows letters, digits, `.`, English commas `,`, and spaces).
- **Safe Conflict Handling and Organization**:
  - **Duplicate Policy**: Auto-rename (`name (1).ext`), Skip existing, Overwrite if newer, or Overwrite directly;
  - **Organize Mode**: Flat into target directory, or grouped into per-extension subfolders;
  - **Boundary Safeguards**: Automatically skips the target subtree when target lies inside source to prevent infinite loops; skips files already residing in target when source equals target; optionally cleans up empty subdirectories after moving, skips same-name same-size files, and supports safe mid-operation cancellation.
- **Minimalist Flat 3:2 Fixed Window and Ten-Language Localization**: Strictly black, white, and blue palette (red reserved for warnings, errors, and Stop), fixed non-resizable 3:2 window without a maximize button, defaulting to Simplified Chinese with live switching via the **Language** dropdown menu between **Follow System**, **简体中文, [Chinese (Simplified)]**, **繁體中文, [Chinese (Traditional)]**, **English, [English]**, **Français, [French]**, **Deutsch, [German]**, **日本語, [Japanese]**, **한국어, [Korean]**, **Português, [Portuguese]**, **Русский, [Russian]**, and **Español, [Spanish]** (keeping Follow System at top and ordering languages as Simplified Chinese, Traditional Chinese, then remaining languages alphabetically by English name, persisted per user across sessions) across the main window, options dialog, About dialog, local/phone storage picker, exported logs, CLI (`--lang`), installer, and uninstaller. Features pure-white dual-pane lists with regular fonts and Windows-style clickable column sorting (`Name`, `Size`, `Date Modified`, `Type`), 6 equal square path-bar icon buttons (Browse, New Folder, Open in Explorer, Back, Forward, Up One Level) with custom flat hover tooltips, equal-sized **Options** and **Start Gather** buttons at top-right, an **About** dialog aligned to the app icon centerline with a clickable GitHub repository link, and a split bottom bar (status on left, progress bar on right).
- **Dual Distribution (Native x64 and x86 Static Builds)**:
  - **Installer (`build/x64/FileGather-Setup-x64.exe` / `build/x86/FileGather-Setup-x86.exe`)**: Defaults to `C:\Program Files\bg2foa-tools\FileGather`; selecting a custom directory via the **Browse...** button automatically installs into `<custom_dir>\bg2foa-tools\FileGather`, while editing the path input box directly installs to the exact path entered without alteration. Both the installer and bundled uninstaller are fully localized in ten languages, automatically following the Windows system UI language by default with no language switcher button. Includes SemVer-based install judgment (blocks same/newer installed versions, prompts to close running instances, preserves custom install path on upgrade), Start Menu and Desktop shortcuts, Windows folder context menu, and a standard uninstaller (cleans up localized shortcuts and automatically removes an empty `bg2foa-tools` folder without affecting other tools).
  - **Portable Single-File (`build/x64/FileGather-x64.exe` / `build/x86/FileGather-x86.exe`)**: Standalone single-file executables covering full GUI and CLI gathering features without touching HKLM installation or shell registry keys.
- **Dual GUI and CLI Modes**: Launches into the GUI when run with no arguments, and provides `gather` and `scan` subcommands (with `--lang` and `--json` support) for automation and scripting.

---

## Project Structure

```text
FileGather/
├── build.ps1                     # One-command unit test + x64/x86 portable and installer build script
├── LICENSE                       # GNU General Public License v3.0
├── README.md                     # Simplified Chinese documentation (default)
├── README.en.md                  # English documentation
├── README.es.md                  # Spanish documentation
├── README.pt.md                  # Portuguese documentation
├── README.fr.md                  # French documentation
├── README.de.md                  # German documentation
├── README.ja.md                  # Japanese documentation
├── README.ko.md                  # Korean documentation
├── .gitignore                    # Git ignore rules
├── src/
│   ├── main.cpp                  # Entry point (GUI / CLI / installer hook)
│   ├── core/                     # Core gathering, directory scanning, and phone storage engine
│   ├── gui/                      # Minimalist flat Win32 GUI (app / dialogs / icons / i18n* / theme)
│   ├── cli/                      # CLI subcommands (gather / scan / --lang / --json)
│   ├── shell/                    # Installed edition context menu and install detection
│   ├── setup/                    # Self-extracting LZMS installer and uninstaller
│   ├── tools/                    # Build-time LZMS package builder (pack_payload)
│   └── res/                      # Original flat icon, manifests, and version resources (.rc)
├── tests/
│   └── test_core.cpp             # Core unit, install path, and 10-language localization test suite
└── build/                        # Build outputs organized by architecture
    ├── x64/                      # 64-bit binaries (FileGather-x64.exe / FileGather-Setup-x64.exe)
    └── x86/                      # 32-bit binaries (FileGather-x86.exe / FileGather-Setup-x86.exe)
```

---

## Building & Testing

### Prerequisites

- Windows 10 / Windows 11
- **LLVM-MinGW (UCRT)** toolchain (`x86_64-w64-mingw32-clang++.exe` and `i686-w64-mingw32-clang++.exe`, along with `windres` and `llvm-readobj`; install `MartinStorsjo.LLVM-MinGW.UCRT` via WinGet or set `LLVM_MINGW_BIN`)

### Build Commands

Run in PowerShell inside the source root directory:

```powershell
# Build and run unit + E2E tests, then build all 4 artifacts into build\x64\ and build\x86\
.\build.ps1

# Quick rebuild without running tests
.\build.ps1 -SkipTests
```

Compiled binaries are placed under `build/x64/` and `build/x86/`:
- `FileGather-Setup-x64.exe` / `FileGather-Setup-x86.exe`: Self-extracting installers
- `FileGather-x64.exe` / `FileGather-x86.exe`: Portable standalone executables

---

## CLI Usage

```powershell
# Version and help
FileGather-x64.exe --version
FileGather-x64.exe --help --lang en-US

# Scan matching files (JSON output)
FileGather-x64.exe scan -s "D:\Photos" -e ".jpg,.png" --json

# Move matching files recursively with auto-rename and empty-subdir cleanup
FileGather-x64.exe gather -s "D:\Docs" -t "D:\Collected" -e ".pdf,.docx" --mode move --conflict rename --cleanup-empty

# Copy mode with per-extension subfolders (source and target may be identical)
FileGather-x64.exe gather -s "D:\Media" -t "D:\Media" --preset image --mode copy --organize by-ext --json
```

---

## License & Disclaimer

This project is free software licensed under the **GNU General Public License v3.0 (GPLv3)**. See [LICENSE](LICENSE) for details.

- **Permitted**: Free use, copying, modification, and redistribution, including commercial use.
- **Required**: Conveying original or modified works requires retaining the copyright notice and GPLv3 license text, providing the complete corresponding source code, and licensing derivative works under **GPLv3**.

**Disclaimer**: This software is provided "AS IS", without warranty of any kind. Always test on copies before batch-moving important files.
