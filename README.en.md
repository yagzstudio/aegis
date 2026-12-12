<div align="center">

# 🛡️ AEGIS-LOCK

**Hardware-triggered protection against unwanted remote access, monitoring and classroom/office management agents on Windows.**

![Platform](https://img.shields.io/badge/platform-Windows%2010%2F11-0078D6?style=flat-square&logo=windows&logoColor=white)
![C++](https://img.shields.io/badge/C%2B%2B-17-00599C?style=flat-square&logo=cplusplus&logoColor=white)
![Dependencies](https://img.shields.io/badge/dependencies-none-brightgreen?style=flat-square)
![License](https://img.shields.io/badge/license-MIT-green?style=flat-square)

🇹🇷 [Türkçe](README.md) · 🇬🇧 **English**

</div>

> ## ⚠️ Legal notice
> This software is provided for **education**, **security testing** and **authorized personal/corporate privacy management** only. You are solely responsible for how you use it. Use it only on systems you **own** or are **explicitly authorized** to manage. Tampering with someone else's system without permission is a crime.

---

## 🎯 What is it?

AEGIS-LOCK detects and neutralizes unwanted remote-access and monitoring agents on Windows. Instead of the usual "kill the process" approach it relies on **suspension**, **smart LAN isolation** and **hardware-based triggering**.

Built with pure **Win32 / C++17** — no Qt, no ImGui, no external UI libraries.

## ✨ Features

- **🖥️ Hardware brightness trigger (DDC/CI & VCP 0x10)** — Watches monitor brightness every second. Reaching the lock value (e.g. `67%`) enables protection; the unlock value (`66%`) restores normal mode.
- **❄️ Quiet process suspension** — Suspends target agents instead of killing them, so the Service Control Manager or watchdog services cannot restart them and the connection freezes without a visible error.
- **🌐 Smart LAN isolation and port locking** — Cuts network access for target agents and blocks the UDP ports they use.
- **🧠 Smart exemptions** — Gateway, local/external DNS servers and `[WhitelistIPs]` entries stay reachable, so your internet connection keeps working.
- **⌨️ Global hotkeys** — `Ctrl + Alt + L` toggles protection, `Ctrl + Alt + H` hides the UI to the tray.

## 🚀 Quick start

1. Copy the `Aegisrelease` folder to your computer.
2. Run `aegisv8.exe` and grant **administrator** rights.
3. Set monitor brightness to **67%** → protection engages automatically.
4. Set brightness to **66%** → protection disengages and the system returns to normal.

| Hotkey | Action |
| :--- | :--- |
| `Ctrl + Alt + L` | Toggle protection manually |
| `Ctrl + Alt + H` | Hide the UI to the system tray |

> ℹ️ The brightness trigger has only been tested on a **Lenovo E24-28**. On another monitor, change `PreferredMonitor` in `aegis.ini` to your model identifier.

## ⚙️ Configuration (`aegis.ini`)

All settings are read from `aegis.ini`. After editing, press **"Reload settings"** in the UI.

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
| `UnlockBrightness` | `66` | Brightness percentage that unlocks |
| `BrightnessPollMs` | `1000` | Brightness polling interval (ms) |
| `PreferredMonitor` | `E24-28` | Target monitor model identifier |

### 🎯 Targets

`[TargetExes]` and `[TargetDirs]` let you customize which `.exe` files are watched and which directories are scanned. Defaults cover **Veyon**, **NetSupport**, **LanSchool**, **TightVNC**, **UltraVNC**, **AnyDesk**, **TeamViewer** and **RustDesk** components.

### 🌐 Whitelist

Add private IP addresses that must never be touched during isolation to `[WhitelistIPs]`, one per line.

## 🔧 Building

No external libraries are needed — the Windows SDK is enough.

**MSVC (Developer Command Prompt)**

```bat
cl /EHsc /std:c++17 /O2 /utf-8 /DUNICODE /D_UNICODE aegisv8.cpp ^
   /link /SUBSYSTEM:WINDOWS dxva2.lib
```

**TDM-GCC / MinGW-w64**

```bat
g++.exe aegisv8.cpp -o aegisv8.exe -std=c++17 -DUNICODE -D_UNICODE ^
    -static -municode -mwindows -ldxva2 -liphlpapi -lole32 -loleaut32 ^
    -luuid -lws2_32 -lshell32 -lgdi32 -luser32 -ladvapi32 -static-libgcc
```

## 📂 Project layout

```text
aegis/
├── cpp/                  # Per-version sources (v3 → v8)
│   └── aegisv8.cpp       # Current version
├── exe/                  # Legacy binaries (v2 → v7.1)
├── Aegisrelease/         # v8.0 portable package
├── aegis.ini             # Sample configuration
└── README.md
```

## 📝 Notes

- `aegis.log` may contain local network details (gateway, DNS) and is therefore excluded from version control.
- Firewall rules and process suspension require administrator rights.
- To disable protection, press `Ctrl + Alt + L` or set brightness to `UnlockBrightness`.

## 📜 License

MIT — see [LICENSE](LICENSE).
