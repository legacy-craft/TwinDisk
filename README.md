# TwinDisk

![License](https://img.shields.io/badge/License-GPLv3-blue.svg)
![Platform](https://img.shields.io/badge/Platform-Windows%20x64-0078D6.svg)
![Development](https://img.shields.io/badge/Development-AI--Assisted-lightgrey.svg)

**TwinDisk** is a lightweight, high-performance native Win32 C++20 folder synchronizer engineered for local drives and high-latency SMB/VPN network shares (such as `Z:\`), with zero external runtime dependencies and zero reliance on `explorer.exe`.

Licensed under the **GNU General Public License v3.0 (GPLv3)**.

<p align="center">
  <img src="assets/screenshot.png" alt="TwinDisk v1.0 UI" width="850">
</p>

---

## Key Features

- **Pure Native Win32 C++20 (Zero Dependencies):** Built exclusively with standard Win32 APIs (`user32`, `gdi32`, `gdiplus`, `comctl32` v6 Visual Styles, `shell32`, `advapi32`, `mpr`). No Qt, wxWidgets, MFC, .NET, or external DLLs.
- **No `explorer.exe` Dependency:** Designed to run reliably even in minimal or alternative Windows shells. Never calls `SHBrowseForFolder`, `IFileOpenDialog`, `SHFileOperation`, or `IShellFolder`.
  - Direct editable path boxes with `WM_DROPFILES` Drag & Drop and non-blocking pure-Win32 Bash-style `Tab` / `Shift+Tab` filesystem autocomplete (longest-common-prefix expansion and navigable dropdown).
  - Command-line support: `TwinDisk.exe "<left_dir>" "<right_dir>"` and language override `--lang=en` (or `/lang:en`, `-l en`).
  - Custom pure-Win32 modal folder picker (`SysTreeView32` + `SysListView32`) powered by `GetLogicalDriveStringsW` and `FindFirstFileExW`, remembering your last path, auto-expanding the tree to the current/deepest existing directory, and supporting sorting by **`Date Modified`** (newest-first on click) to locate recent work immediately.
- **Native Windows 10/11 Dark Mode Support:** Automatically adapts borders, rounded input fields, `ListView` rows, headers, tree controls, progress overlay, and dropdowns to the active Windows theme.
- **Fast Parallel Scanner (VPN / SMB Optimized):**
  - Scans Left and Right folders simultaneously on parallel threads using `FindFirstFileExW` (`FindExInfoBasic` + `FIND_FIRST_EX_LARGE_FETCH`) with live elapsed timer, file/folder counters, and instant `Cancel`.
  - Flat single-folder mode by default, plus an optional **`Subdirs`** toggle (off by default) for occasional recursive checks (safely skipping directory reparse points).
  - Supports comparing against an uncreated destination folder (when its drive or SMB share root is reachable) and creates the target directory chain automatically on sync.
  - 2-second timestamp tolerance (`20000000` 100ns units) to avoid false diffs between local NTFS and remote SMB shares.
- **Compact Single-Row Icon Toolbar & Dynamic Extension Bar:**
  - Single-row rounded toolbar (`7px` radius) with subtle group dividers and tooltips in all 6 languages: **`Compare (F5)`**, icon toggle pairs (`L→R | R→L`, `Diff | Equal`, `Duplicates | Singles`, `Subdirs | Asymmetric`), and **`Synchronize | Pause/Resume | Cancel`**.
  - **Asymmetric (Mirror) mode** to mark orphan files on the right for deletion (`X`).
  - **Dynamic extension toggle bar** automatically generated from the unique file extensions found in the scanned folders (with `[ All ]` toggle, automatic multi-row wrapping, matching `#2563EB` active chips, and automatic exclusion of trailing numeric PTC Creo revision suffixes such as `.1`, `.22`, `.697` so `.prt.N`/`.drw.N` group cleanly under `.prt`/`.drw`).
  - Virtual `ListView` (`LVS_OWNERDATA`) with `NM_CUSTOMDRAW` color coding and click / `Space` action cycling (`->` / `<-` / `Ignore`).
- **VPN/SMB-Optimized Copy Engine, Pause/Resume & Stabilized ETA:**
  - Synchronizes **only the currently visible, filtered files** with active actions.
  - Adaptive **4–6 worker thread pool** with small-file-first ordering, per-session directory and drive/UNC caches, long-path (`\\?\` / `\\?\UNC\`) handling, and read-only checks skipped for new/writable targets.
  - Single-handle buffered streaming (`256 KB` / `1 MB` reusable per-worker buffers) with atomic staging (`~td_<pid>_<seq>.tmp` -> same-handle byte-size verification -> `SetFileTime` preservation -> `MoveFileExW` replace without stalling SMB shares with forced write-through), transient VPN error retries, lock retries, and automatic `.tmp` cleanup (both on failure/cancellation and for stale orphans older than 1 hour left behind by crashes or VPN drops).
  - Real-time byte-level progress bar with throughput readout (`MB/s` / `KB/s`), **Pause / Resume** (`⏸` / `▶`) that accurately freezes ETA, instant **Cancel**, and dampened **ETA** estimation.
- **Automatic OS Language Detection (6 Languages):**
  - Automatically follows the Windows UI language (**English**, **Français**, **Italiano**, **Español**, **Deutsch**, **Svenska**, defaulting to **English** if unsupported) with zero manual UI clutter, and persists last-used paths and picker sort preferences in `HKCU\Software\TwinDisk`.

---

## Building from Source

### Prerequisites
- Windows 10 / 11 (x64)
- Visual Studio 2022 (or Build Tools for Visual Studio) with the **Desktop development with C++** workload

### Compile Executable (MSVC x64)
Open **x64 Native Tools Command Prompt for VS** and run:

```cmd
cl.exe /nologo /std:c++20 /O2 /W4 /WX /EHsc /utf-8 /DUNICODE /D_UNICODE main.cpp /Fe:TwinDisk.exe /link /SUBSYSTEM:WINDOWS user32.lib gdi32.lib gdiplus.lib comctl32.lib shell32.lib advapi32.lib mpr.lib
```

### Automated Builds, Installer & Upgrades (GitHub Actions)
The included workflow (`.github/workflows/build.yml`) runs on `windows-latest`, compiles `TwinDisk.exe` with embedded Win32 `VERSIONINFO`, and builds **`TwinDisk-Setup-<version>.exe`** (Inno Setup 6 installer in all 6 languages).

The installer uses a fixed `AppId` GUID, detects any previously installed version in the Windows Registry, preserves the existing installation folder (`UsePreviousAppDir=yes`) and scope (`UsePreviousPrivileges=yes`), and closes any running instance (`CloseApplications=yes`) for clean in-place upgrades.

- Pushing to `main`/`master` generates version `<latest_tag>.<run_number>` (e.g., `1.0.<run_number>`).
- Pushing a version tag (e.g., `git tag v1.0 && git push origin v1.0`) compiles version `1.0` and automatically publishes a GitHub Release with `TwinDisk-Setup-1.0.exe` attached.

---

## Usage

1. Type (using `Tab` for Bash-style directory completion), drag & drop, or browse (`...`) for the **Left** and **Right** folders.
2. Optionally enable the **Subdirs** icon toggle for a recursive comparison, then click **Compare (F5)** (or press `F5` / `Enter`).
3. Use the icon filter toggles (`L→R`, `R→L`, `Diff`, `Equal`, `Duplicates`, `Singles`), the **Asymmetric (Mirror)** toggle, and the **Extension** chips to narrow down the files to sync (hover any icon button for its tooltip).
4. Click any row (or press `Space`) to manually override an individual file's sync direction (`->`, `<-`, `Ignore`).
5. Click **Synchronize** to execute the operation across the currently visible filtered files; use **Pause / Resume** (`⏸` / `▶`) or **Cancel** (`✖`) at any time while monitoring throughput and ETA.

---

## Scope & Maintenance

**TwinDisk** is a personal **"scratch your own itch"** project built primarily for my own daily use on older hardware, and the current release already covers everything I need. I'm sharing it under **GPLv3** in the hope that others find it useful too.

You are very welcome to share feedback, report bugs, or fork the repository to adapt it to your own workflow — just keep in mind that future updates and fixes will mainly follow my own day-to-day needs and available time rather than a public feature roadmap.

## 📄 License

Distributed under the [GNU General Public License v3.0 (GPLv3)](LICENSE).
