# TwinDisk

![License](https://img.shields.io/badge/License-GPLv3-blue.svg)
![Platform](https://img.shields.io/badge/Platform-Windows%20x64-0078D6.svg)
![Development](https://img.shields.io/badge/Development-AI--Assisted-lightgrey.svg)

**TwinDisk** is a lightweight, high-performance native Win32 C++20 single-folder synchronizer engineered for local drives and high-latency SMB/VPN network shares (such as `Z:\`), with zero external runtime dependencies and zero reliance on `explorer.exe`.

Licensed under the **GNU General Public License v3.0 (GPLv3)**.

---

## Key Features

- **Pure Native Win32 C++20 (Zero Dependencies):** Built exclusively with standard Win32 APIs (`user32`, `gdi32`, `comctl32` v6 Visual Styles, `shell32`, `advapi32`). No Qt, wxWidgets, MFC, .NET, or external DLLs.
- **No `explorer.exe` Dependency:** Designed to run reliably even in minimal or alternative Windows shells. Never calls `SHBrowseForFolder`, `IFileOpenDialog`, `SHFileOperation`, or `IShellFolder`.
  - Direct editable path boxes with `WM_DROPFILES` Drag & Drop and pure-Win32 `Tab` / dropdown filesystem autocomplete.
  - Command-line support: `TwinDisk.exe "<left_dir>" "<right_dir>"`.
  - Custom pure-Win32 modal folder picker with expandable drive/folder tree (`SysTreeView32`) and folder list (`SysListView32`) powered by `GetLogicalDriveStringsW` and `FindFirstFileExW`.
- **Native Windows 10/11 Dark Mode Support:** Automatically adapts borders, `ListView` rows, headers, tree controls, and dropdowns to the active Windows theme.
- **Fast Non-Recursive Parallel Scanner (VPN / SMB Optimized):**
  - Scans Left and Right folders simultaneously on parallel threads using `FindFirstFileExW` (`FindExInfoBasic` + `FIND_FIRST_EX_LARGE_FETCH`), skipping subdirectories and avoiding shell icon extraction latency.
  - 2-second timestamp tolerance (`20000000` 100ns units) to avoid false diffs between local NTFS and remote SMB shares.
- **Interactive Filtering & Dynamic Extension Bar:**
  - Status toggle buttons (`L->R`, `Equal`, `Diff`, `R->L`) plus `Duplicates` and `Singles` toggles.
  - **Asymmetric (Mirror) mode** to mark orphan files on the right for deletion (`X`).
  - **Dynamic extension toggle bar** automatically generated from the unique file extensions found in the scanned folders (with `[ All ]` toggle, automatic multi-row wrapping, and automatic exclusion of trailing numeric PTC Creo revision suffixes such as `.1`, `.22`, `.697` so `.prt.N`/`.drw.N` group cleanly under `.prt`/`.drw`).
  - Virtual `ListView` (`LVS_OWNERDATA`) with `NM_CUSTOMDRAW` color coding and click / `Space` action cycling (`->` / `<-` / `Ignore`).
- **4-Thread Parallel Copy Engine:**
  - Synchronizes **only the currently visible, filtered files** with active actions.
  - Uses a 4-worker thread pool with `CopyFileExW` (`COPY_FILE_NO_BUFFERING` for files > 10 MB, with automatic fallback) and exact `SetFileTime` timestamp preservation.
- **Multilingual UI (6 Languages):**
  - Built-in support for **English**, **Français**, **Italiano**, **Español**, **Deutsch**, and **Svenska**.
  - Automatically detects the Windows UI language on first launch and persists user selection in `HKCU\Software\TwinDisk`.

---

## Building from Source

### Prerequisites
- Windows 10 / 11 (x64)
- Visual Studio 2022 (or Build Tools for Visual Studio) with the **Desktop development with C++** workload

### Compile Portable Executable (MSVC x64)
Open **x64 Native Tools Command Prompt for VS** and run:

```cmd
cl.exe /nologo /std:c++20 /O2 /W4 /WX /EHsc /DUNICODE /D_UNICODE main.cpp /Fe:TwinDisk.exe /link /SUBSYSTEM:WINDOWS user32.lib gdi32.lib comctl32.lib shell32.lib advapi32.lib
```

### Automated Builds, Installer & Upgrades (GitHub Actions)
The included workflow (`.github/workflows/build.yml`) runs on `windows-latest`, compiles `TwinDisk.exe` with embedded Win32 `VERSIONINFO`, and builds **`TwinDisk-Setup-<version>.exe`** (Inno Setup 6 installer in all 6 languages).

The installer uses a fixed `AppId` GUID, detects any previously installed version in the Windows Registry, preserves the existing installation folder (`UsePreviousAppDir=yes`) and scope (`UsePreviousPrivileges=yes`), and closes any running instance (`CloseApplications=yes`) for clean in-place upgrades.

- Pushing to `main`/`master` generates version `<latest_tag>.<run_number>` (e.g., `1.0.<run_number>`).
- Pushing a version tag (e.g., `git tag v1.0 && git push origin v1.0`) compiles version `1.0` and automatically publishes a GitHub Release with `TwinDisk-Setup-1.0.exe` attached.

---

## Usage

1. Enter, drag & drop, or browse (`...`) for the **Left** and **Right** folders.
2. Click **Compare (F5)** (or press `F5` / `Enter`).
3. Use the **Show** filters, **Asymmetric (Mirror)** option, and **Extension** buttons to narrow down the files to sync.
4. Click any row (or press `Space`) to manually override an individual file's sync direction (`->`, `<-`, `Ignore`).
5. Click **Synchronize** to execute the operation across the currently visible filtered files.

---

## Scope & Maintenance

**TwinDisk** is a personal **"scratch your own itch"** project built primarily for my own daily use on older hardware, and the current release already covers everything I need. I'm sharing it under **GPLv3** in the hope that others find it useful too.

You are very welcome to share feedback, report bugs, or fork the repository to adapt it to your own workflow — just keep in mind that future updates and fixes will mainly follow my own day-to-day needs and available time rather than a public feature roadmap.

## 📄 License

Distributed under the [GNU General Public License v3.0 (GPLv3)](LICENSE).
