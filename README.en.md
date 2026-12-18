<div align="center">

# 🛡️ AEGIS-LOCK

**Hardware-triggered protection against unwanted remote access, monitoring and classroom/office management agents on Windows.**

![Platform](https://img.shields.io/badge/platform-Windows%2010%2F11-0078D6?style=flat-square&logo=windows&logoColor=white)
![C++](https://img.shields.io/badge/C%2B%2B-17-00599C?style=flat-square&logo=cplusplus&logoColor=white)
![Version](https://img.shields.io/badge/version-v9.0-blue?style=flat-square)
![Dependencies](https://img.shields.io/badge/dependencies-none-brightgreen?style=flat-square)
![License](https://img.shields.io/badge/license-MIT-green?style=flat-square)

🇹🇷 [Türkçe](README.md) · 🇬🇧 **English**

</div>

> ## ⚠️ Legal notice
> This software is provided for **education**, **security testing** and **authorized personal/corporate privacy management** only. You are solely responsible for how you use it. Use it only on systems you **own** or are **explicitly authorized** to manage. Tampering with someone else's system without permission is a crime.

---

## 🎯 What is it?

AEGIS-LOCK detects and neutralizes unwanted remote-access and monitoring agents on Windows. Instead of the usual "kill the process" approach it relies on **suspension**, **smart LAN isolation** and **hardware-based triggering**.

Built with pure **Win32 / C++17** — no Qt, no ImGui, no external UI libraries and no runtime dependencies.

## ✨ Features

- **🖥️ Universal DDC/CI monitor support** — The fixed monitor model requirement is gone. Every connected DDC/CI-capable monitor is discovered automatically using the High-Level API, Low-Level VCP `0x10` and MCCS capability queries.
- **🖱️ Monitor Select window** — The **Monitor Select** button scans connected monitors and lists model name, display device (`\\.\DISPLAY1`), current brightness percentage and read method. The "Auto" option picks the first monitor whose brightness is readable; the selection is stored as a persistent ID in `aegis.ini`.
- **🔔 Alternate trigger (`AlternateTriggerKey`)** — For monitors whose brightness cannot be read instantly, protection can be toggled with a global hotkey. Default is `F8`; `Fn+F8` works directly when the firmware delivers it to Windows as `F8`. Any combination such as `Ctrl+Alt+B` can be configured from Settings (`none` / `off` disables it).
- **⚙️ Dark-themed Win32 Settings UI** — Every `aegis.ini` field (protection modes, intervals, brightness thresholds, alternate hotkey, monitor selection, target processes/folders and whitelist IPs) is editable in one clean window. **Save & Apply** validates inputs, writes `aegis.ini` and reloads the engine instantly.
- **🖥️ Hardware brightness trigger (DDC/CI & VCP 0x10)** — Watches the selected/automatic monitor's brightness. Reaching the lock value (e.g. `67%`) enables protection; the unlock value (`66%`) restores normal mode.
- **❄️ Quiet process suspension** — Suspends target agents instead of killing them, so the Service Control Manager or watchdog services cannot restart them and the connection freezes without a visible error.
- **🌐 Smart LAN isolation and port locking** — Cuts network access for target agents and blocks the UDP ports they use.
- **🧠 Smart exemptions** — Gateway, local/external DNS servers and `[WhitelistIPs]` entries stay reachable, so your internet connection keeps working.
- **⌨️ Global hotkeys** — `Ctrl + Alt + L` toggles protection, `Ctrl + Alt + H` hides the UI to the tray.

## 🚀 Quick start

1. Copy the `Aegisrelease` folder to your computer.
2. Run `aegisv9.exe` and grant **administrator** rights.
3. Pick a target monitor with **Monitor Select** (or leave it on "Auto").
4. Set brightness to **67%** → protection engages automatically; set it to **66%** → protection disengages.
5. On a monitor whose brightness cannot be read, use `F8` (or the alternate hotkey from Settings) to toggle protection.

| Hotkey | Action |
| :--- | :--- |
| `Ctrl + Alt + L` | Toggle protection manually |
| `Ctrl + Alt + H` | Hide / restore the UI |
| `F8` (configurable) | Alternate trigger — toggle protection |

> ℹ️ **Fn+F8 note:** `Fn` is handled in hardware. If the laptop firmware sends `Fn+F8` to Windows as `F8`, `AlternateTriggerKey=F8` is enough. If another combination is needed, set e.g. `Ctrl+Alt+B` in the Settings window.

## ⚙️ Configuration (`aegis.ini`)

All settings are read from `aegis.ini`. The recommended way is the **Settings** window; if you edit the file manually, press **Reload Settings** afterwards.

| Parameter | Default | Description |
| :--- | :---: | :--- |
| `WatchdogIntervalMs` | `400` | Process/policy check interval (ms) |
| `PolicyCheckCycles` | `4` | Policy validation cycle multiplier |
| `NeutralizeTargetProcesses` | `1` | Enable target neutralization (`1`/`0`) |
| `SuspendInsteadOfKill` | `1` | Suspend instead of terminate (SCM bypass) |
| `BlockTargetUdpPorts` | `1` | Block target agents' UDP ports |
| `SmartLanProtection` | `1` | Keep gateway and DNS reachable |
| `StrictBlockAllInbound` | `0` | Strictly block all inbound connections |
| `BrightnessTriggerEnabled` | `1` | DDC/CI brightness trigger |
| `LockBrightness` | `67` | Brightness percentage that locks |
| `UnlockBrightness` | `66` | Brightness percentage that unlocks (`-1` = disabled) |
| `BrightnessPollMs` | `1000` | Brightness polling interval (ms) |
| `PreferredMonitor` | *(empty)* | Empty = automatic. Monitor Select writes a persistent ID such as `\\.\DISPLAY1\|Model\|0`. Legacy model substrings (`E24-28`) are still supported. |
| `AlternateTriggerKey` | `F8` | Global alternate trigger for monitors whose brightness is unreadable. Examples: `F8`, `Fn+F8`, `Ctrl+Alt+B`. Empty / `none` / `off` = disabled. |

### 🎯 Targets

`[TargetExes]` and `[TargetDirs]` let you customize which `.exe` files are watched and which directories are scanned. Defaults cover **Veyon**, **NetSupport**, **LanSchool**, **TightVNC**, **UltraVNC**, **AnyDesk**, **TeamViewer** and **RustDesk** components.

### 🌐 Whitelist

Add private IP addresses that must never be touched during isolation to `[WhitelistIPs]`, one per line.

## 🔧 Building

No external libraries are needed — the Windows SDK is enough. Source file: `cpp/aegisv9.cpp`.

**MSVC (Developer Command Prompt)**

```bat
cl /EHsc /std:c++17 /O2 /utf-8 /DUNICODE /D_UNICODE cpp\aegisv9.cpp ^
   /link /SUBSYSTEM:WINDOWS dxva2.lib
```

**TDM-GCC / MinGW-w64**

```bat
g++.exe cpp\aegisv9.cpp -o aegisv9.exe -std=c++17 -DUNICODE -D_UNICODE ^
    -static -municode -mwindows -ldxva2 -liphlpapi -lole32 -loleaut32 ^
    -luuid -lws2_32 -lshell32 -lgdi32 -luser32 -ladvapi32 -static-libgcc
```

## 📂 Project layout

```text
aegis/
├── cpp/                  # Per-version sources (v3 → v9)
│   └── aegisv9.cpp       # Current version
├── exe/                  # Legacy binaries (v2 → v7.1)
├── Aegisrelease/         # v9.0 portable package
│   ├── aegisv9.exe
│   ├── aegisv8.exe       # Previous release (kept)
│   ├── aegis.ini
│   ├── okubeni.txt
│   └── README.md
├── aegis.ini             # Sample configuration
├── README.en.md
└── README.md
```

## 📝 Notes

- `aegis.log` may contain local network details (gateway, DNS) and is therefore excluded from version control.
- Firewall rules and process suspension require administrator rights.
- If the selected monitor is disconnected or its brightness is unreadable, AEGIS-LOCK does not silently fall back to another monitor; it logs a clear warning and suggests the alternate hotkey.
- To disable protection, press `Ctrl + Alt + L`, use the alternate hotkey, or set brightness to `UnlockBrightness`.

## 📜 License

MIT — see [LICENSE](LICENSE).
