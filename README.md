<div align="center">

# FrankACER

**High-Precision Auto Clicker**

[![Platform](https://img.shields.io/badge/Platform-Windows-blue)](https://www.microsoft.com/windows)
[![C++](https://img.shields.io/badge/C++-17-blue.svg)](https://en.cppreference.com/w/cpp/17)
[![Qt](https://img.shields.io/badge/Qt-6.11-41CD52.svg)](https://www.qt.io)
[![Build](https://img.shields.io/badge/Build-CMake%20%2B%20Ninja-orange.svg)](https://cmake.org)
[![License](https://img.shields.io/badge/License-Limited-red.svg)](LICENSE)

<p>
  <b>Windows Only</b> &middot; <b>Microsecond Timing Compensation</b> &middot; <b>NTP/HTTP Time Sync</b> &middot; <b>Adaptive Point Learning</b>
</p>

</div>

---

## Overview

FrankACER is a **high-precision scheduled auto-clicker** for Windows. It triggers mouse clicks at absolute timestamps with microsecond-level timing compensation. An adaptive per-point learning optimizer continuously improves click accuracy based on historical execution data. Dual-protocol NTP/HTTP time offset measurement provides network-aware submission advance recommendations.

**Core philosophy: Absolute time trigger + Dynamic compensation = Sub-millisecond precision.**

## Features

### Precision Timing Engine

- **Absolute time trigger** — System clock + trigger time + offset computes exact `steady_clock` execution moment
- **Microsecond timing compensation** — `PrecisionWait::waitUntil()` spin-waits to target moment using high-precision timer
- **CPU P-Core binding** — Auto-detects performance cores, binds worker thread to eliminate scheduler migration jitter
- **Spin warmup** — 500us `_mm_pause` pre-heats CPU pipeline before hot loop, stabilizes first-frame latency
- **Sleep(1) CPU yield** — Yields time slice every 64 clicks, UI stays responsive with zero stutter

### Smart Compensation Optimizer

- **Per-point historical learning** — Each click coordinate maintains independent error history, dynamically adjusts compensation
- **RTT inverse-weighted offset** — Compensation calculated by weighted history, higher credibility data gets higher weight
- **SQLite persistence** — Compensation history persisted to disk, survives across sessions
- **Batch transaction commit** — Merged writes every 128 clicks, peak latency reduced by 80%

### NTP / HTTP Time Offset Monitoring

- **Dual protocol** — NTP (UDP) precision clock verification + HTTP (Date header) network latency measurement
- **RTT-weighted offset average + median RTT algorithm** — Time advance estimator designed for jittery HTTP environments
- **Intelligent PASS/FAIL** — NTP mode uses EMA smoothing + threshold; HTTP mode is measurement-only
- **Suggested Advance** — Automatically computes HTTP submission advance (|offset| + RTT/2)

### Anti-Freeze Architecture

- **Worker thread pre-formatting** — Display lines formatted in worker thread, main thread zero re-computation
- **SendInput pre-compute batching** — 256 points per batch with yield between batches for UI event processing
- **50ms log throttling** — Merges high-frequency log refreshes, avoids QTextEdit reflow storm
- **COPY-THEN-RELEASE locking** — Critical section copies data and releases immediately, hold time < 0.3ms

### UI

- **10 terminal themes** — Matrix / Dracula / One Dark / Solarized / Nord / Tokyo Night and more
- **VIM-style scrolling** — J/K keys scroll all 6 pages
- **24 hotkeys fully covered** — 10 main mode + 14 Hack mode, all with logging
- **Toast feedback** — Instant status toast for hotkey actions
- **Mouse return** — Auto-returns to title bar center after task completion

## Getting Started

### Requirements

| Dependency | Version | Notes |
|------------|---------|-------|
| Windows | 10/11 | Only supports Windows (SendInput / SetCursorPos / P-Core detection) |
| MSVC | 2022 | C++17 compiler |
| Qt | 6.x | Widgets / Core / Gui / Sql modules |
| CMake | >= 3.16 | Build system |
| Ninja | any | Recommended generator |

### Build

```bash
# 1. Clone
git clone https://github.com/YOUR_USERNAME/FrankACER.git
cd FrankACER

# 2. Configure Qt path (edit CMAKE_PREFIX_PATH in CMakeLists.txt)
#    set(CMAKE_PREFIX_PATH "D:/Programs/QT/6.11.0/msvc2022_64" ...)

# 3. Build
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build

# 4. Output
#    build/bin/FrankACER.exe
```

### Create MSI Installer

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
cpack -G WIX
```

The MSI installer includes Qt runtime DLLs, plugins, and SQLite driver.

### Configuration

On first run, `FrankACER.ini` is generated in the application directory:

```ini
[General]
trigger_time=09:00:00        # Trigger time
offset=500                    # Advance offset (ms)
repeat_count=1                # Repeat count
repeat_interval=0             # Repeat interval (ms)
first_point_compensation=100  # First point compensation (ns)
```

Coordinates and delays are set interactively via Hack mode, or by editing the INI directly.

## Hotkeys

### Main Mode

| Key | Action | Description |
|-----|--------|-------------|
| **T** | TEST Execute | Run a TEST task immediately |
| **H** | Enter Hack | Enter advanced configuration mode |
| **R** | Reload | Re-read INI configuration |
| **A** | DAILY Tasks | View daily scheduled task plan |
| **V** | TEST Tasks | View TEST task plan and results |
| **U** | Cycle Theme | Cycle through 10 terminal themes |
| **N** | Program Info | Show version, author, system status |
| **S** | Save Config | Save current parameters to INI |
| **J / K** | Scroll | VIM-style down/up scrolling |
| **E** | Exit | Close application |

### Hack Mode (enter with H)

| Key | Action |
|-----|--------|
| **T** | Set trigger time |
| **D** | Set delays |
| **O** | Set offset |
| **C** | Pick coordinates (interactive overlay) |
| **R** | Set repeat parameters |
| **P** | Set first-point compensation |
| **I** | Increment first-point compensation (+50ns) |
| **B** | Set warmup position |
| **L** | View log |
| **N** | NTP/HTTP time offset monitor |
| **M** | Hack manual |
| **J / K** | VIM scroll |
| **H** | Exit Hack mode |
| **X** | Stop current task |

## Themes

10 built-in terminal-style themes, cycle with **U**:

| # | Name | Style |
|---|------|-------|
| 0 | Matrix | Green matrix |
| 1 | Dracula | Dark purple |
| 2 | One Dark | Atom-inspired |
| 3 | Solarized Dark | Solarized dark |
| 4 | Solarized Light | Solarized light |
| 5 | Tokyo Night | Tokyo nightscape |
| 6 | Nord | Nordic aurora |
| 7 | Gruvbox Dark | Warm retro |
| 8 | Catppuccin Mocha | Cat-themed |
| 9 | Monokai Pro | Professional |

## Project Structure

```
FrankACER/
├── CMakeLists.txt                   # Main build file + CPack/MSI
├── LICENSE                          # FrankACER Limited License (text)
├── LICENSE.rtf                      # FrankACER Limited License (RTF for WiX)
├── README.md                        # This file
├── CHANGELOG.md                     # Version history
├── wix/
│   └── shortcuts.wxi                # Custom shortcuts (AppUserModel.ID fix)
├── res/
│   ├── app_icon.png                 # 64x64 app icon (embedded in exe)
│   ├── app_icon.ico                 # Multi-size ICO (shell display)
│   ├── app_icon.rc                  # Windows resource script
│   └── icons.qrc                    # Qt resource file
├── src/
│   ├── main.cpp                     # Entry / icon / VersionInfo
│   ├── MainWindow.h/cpp             # Main window / hotkeys / status
│   ├── CoreEngine.h/cpp             # Core engine / task queue / scheduler
│   ├── PrecisionWait.h/cpp          # High-precision wait (spin-wait)
│   ├── MicrosecondOptimizer.h/cpp   # CPU binding / P-Core detection
│   ├── SmartCompensationOptimizer.h/cpp  # Per-point compensation / SQLite
│   ├── SendInputPrecomputer.h/cpp   # Win32 INPUT pre-computation
│   ├── SpinCalibrator.h/cpp         # Spin calibration (delay measurement)
│   ├── SystemClockMonitor.h/cpp     # System clock drift monitor
│   ├── CoordinatePicker.h/cpp       # Interactive coordinate picker
│   ├── NtpSyncDialog.h/cpp          # NTP/HTTP time offset dialog
│   ├── NtpSyncer.h/cpp              # NTP client
│   ├── NtpPluginInterface.h         # NTP plugin interface
│   ├── PluginManager.h/cpp          # Plugin manager
│   ├── HackDialog.h/cpp             # Hack mode dialog
│   ├── ThemeManager.h/cpp           # 10 theme management
│   ├── ConfigManager.h/cpp          # INI config (batch save)
│   ├── EnhancedLogger.h/cpp         # Enhanced logger (throttle + file)
│   ├── ParamArea.h/cpp              # Parameter display
│   ├── DisplayArea.h/cpp            # Multi-page display
│   ├── StatusBarWidget.h/cpp        # Status bar
│   ├── HotkeyManager.h/cpp          # Hotkey manager
│   └── VersionInfo.h                # Version metadata (Single Source of Truth)
└── plugins/
    └── ntp_syncer_plugin/
        ├── CMakeLists.txt           # Plugin build
        ├── ntp_syncer_plugin.json   # Plugin metadata + NTP server list
        └── NtpSyncerPluginImpl.h/cpp # NTP plugin implementation
```

## Timing Compensation Algorithms

### Advance Calculation

```
Trigger time = Target time - offset(ms)
Actual execution = Trigger time - dynamic_compensation(per-point) - first_point_compensation
```

### HTTP Suggested Advance Algorithm

Computes recommended submission advance for HTTP servers:

```
offset_final = Σ(offset_i / RTT_i) / Σ(1 / RTT_i)   // RTT inverse-weighted
RTT_final    = Median(RTT_i)                           // Median RTT
advance      = |offset_final| + RTT_final / 2           // Advance
```

- Lower-RTT samples get higher weight, matching network delay physics
- Median RTT is immune to突发 network jitter
- All valid samples participate, no truncation

### Adaptive Per-Point Compensation

```
For each click coordinate point_i:
  historical_errors = error history (persisted in SQLite)
  point_compensation = weighted historical compensation
  total_compensation = global_compensation + point_compensation
```

## Version History

See [CHANGELOG.md](CHANGELOG.md) for full details.

| Version | Date | Highlights |
|---------|------|------------|
| V0.0.5 | 2026-04 | Unified metadata / NTP optimization / J/K scroll / HTTP time advance / MSI packaging |
| V0.0.3B | 2026-04 | Anti-freeze / table redesign / theme system |
| V0.0.3A | 2026-04 | Worker thread / COPY-THEN-RELEASE lock |

## License

**FrankACER Limited License**

FrankACER is proprietary software. All intellectual property rights including copyrights, patent rights, trademark rights, and trade secret rights belong exclusively to Frank.

Limited personal, non-commercial use is permitted. Reverse engineering, modification, redistribution, and commercial use are strictly prohibited.

See [LICENSE](LICENSE) for the full agreement.

Contact: Deadship2003@gmail.com

---

<div align="center">

**FrankACER** &mdash; a trademark of Frank. All rights reserved.

</div>
