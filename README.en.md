🇹🇷 [Türkçe](README.md) | 🇬🇧 **English**

# 🛡️ AEGIS-LOCK v8.0

> ## ⚠️ Legal Disclaimer
> This software has been developed solely for **education**, **system security testing**, and **authorized personal/corporate privacy management**. The end user assumes full responsibility for its use.
>
> Use only on systems you **own** or have **written permission** to access. Unauthorized interference with someone else's system is a crime.

**AEGIS-LOCK** is an advanced protection and privacy tool developed against unwanted remote access, monitoring, and classroom/office management agents on Windows systems, offering **hardware-based triggers**, **silent process suspension (Suspend)**, and **smart local area network (LAN) isolation**.

It is written in pure **Win32 / C++17**. It does not use external UI libraries such as Qt or ImGui.

---

## 🚀 Quick Start

1. Copy the `Aegisrelease` folder to your computer.
2. Double-click `aegisv8.exe` and grant **administrator privileges**.
3. Set the monitor brightness to **67%** → protection activates automatically.
4. Set the brightness to **66%** → protection turns off and the system returns to normal mode.

| Shortcut | Function |
| :--- | :--- |
| `Ctrl + Alt + L` | Manually toggle protection on / off |
| `Ctrl + Alt + H` | Hide the interface to the system tray / background |

> ℹ️ The brightness trigger has currently only been tested on the **Lenovo E24-28**. If you are using a different monitor, you need to replace the `PreferredMonitor` value in `aegis.ini` with your own model identifier.

---

## 🚀 Key Features

* **🖥️ Hardware-Based Brightness Trigger (DDC/CI & VCP 0x10):** Monitors screen brightness at millisecond intervals. When set to the configured target brightness value (e.g., `67%`), it automatically activates protection; when lowered to the unlock value (`66%`), it immediately returns the system to normal mode.
* **❄️ Silent Process Freezing (Suspend Mode):** Instead of directly terminating (Kill) target agent processes, it suspends them using the `SuspendInsteadOfKill` mechanism. This prevents the Service Control Manager (SCM) or watchdog services from restarting the process and freezes the connection without triggering disconnect errors on the remote side.
* **🌐 Smart LAN Isolation and Port Locking:**
  * Scans system directories to immediately cut off network access for target agents.
  * Detects and locks active UDP ports used by the agents.
  * **Smart Exemption (Smart LAN Protection):** Automatically exempts the gateway, local/external DNS servers, and custom addresses in the `[WhitelistIPs]` list to prevent your internet connection from dropping.
* **⌨️ Instant Shortcut Control and Privacy:**
  * `Ctrl + Alt + L`: Manually lock / unlock protection.
  * `Ctrl + Alt + H`: Hide the interface to the system tray / background.

---

## ⚙️ Configuration (`aegis.ini`)

The application reads all of its settings from the `aegis.ini` file. After making changes to the file, simply click the **"Ayarları Yenile"** (Refresh Settings) button in the interface.

| Parameter | Default | Description |
| :--- | :---: | :--- |
| `WatchdogIntervalMs` | `400` | Process and rule inspection loop interval (ms) |
| `PolicyCheckCycles` | `4` | Policy verification period multiplier |
| `NeutralizeTargetProcesses` | `1` | Enable/disable neutralizing target processes (`1`/`0`) |
| `SuspendInsteadOfKill` | `1` | Suspend processes instead of killing them (SCM prevention) |
| `BlockTargetUdpPorts` | `1` | Automatically block target agent UDP ports |
| `SmartLanProtection` | `1` | Smart isolation protecting gateway and DNS servers |
| `StrictBlockAllInbound` | `0` | Strict mode to block all inbound connections |
| `BrightnessTriggerEnabled` | `1` | DDC/CI monitor brightness trigger |
| `LockBrightness` | `67` | Brightness percentage that automatically starts protection |
| `UnlockBrightness` | `66` | Brightness percentage that disables protection |
| `BrightnessPollMs` | `1000` | Monitor brightness polling interval (ms) |
| `PreferredMonitor` | `E24-28` | Target monitor model identifier |

### 🎯 Target Scope (`[TargetExes]` & `[TargetDirs]`)

The executable files (`.exe`) to monitor and the system directories to scan can be customized via the configuration file. By default, it covers **Veyon**, **NetSupport**, **LanSchool**, **TightVNC**, **UltraVNC**, **AnyDesk**, **TeamViewer**, and **RustDesk** components.

### 🌐 Whitelist (`[WhitelistIPs]`)

Add custom IP addresses that should not be touched during isolation, one per line.

---

## 📂 Project Structure

```text
aegis/
├── cpp/                  # Source code by version (v3 → v8)
│   ├── aegisv3.cpp
│   ├── aegisv4.cpp
│   ├── aegisv5.cpp
│   ├── aegisv6.cpp
│   ├── aegisv7.0.cpp
│   ├── aegisv7.1.cpp
│   └── aegisv8.cpp       # Current version
├── exe/                  # Older compiled versions (v2 → v7.1)
├── Aegisrelease/         # v8.0 portable package
│   ├── aegisv8.exe
│   ├── aegis.ini
│   └── README.md
├── aegis.ini             # Sample configuration
└── README.md
```

---

## 🔧 Building

Requires no external libraries; only the Windows SDK is needed.

### MSVC (Developer Command Prompt)

```bat
cl /EHsc /std:c++17 /O2 /utf-8 /DUNICODE /D_UNICODE aegisv8.cpp ^
   /link /SUBSYSTEM:WINDOWS dxva2.lib
```

### TDM-GCC / MinGW-w64

```bat
g++.exe aegisv8.cpp -o aegisv8.exe -std=c++17 -DUNICODE -D_UNICODE ^
    -static -municode -mwindows -ldxva2 -liphlpapi -lole32 -loleaut32 ^
    -luuid -lws2_32 -lshell32 -lgdi32 -luser32 -ladvapi32 -static-libgcc
```

---

## 📝 Notes

* The `aegis.log` file is excluded from version control because it may contain local network information (gateway, DNS).
* Firewall rules and process suspension will not work without administrator privileges.
* To turn off protection, press `Ctrl + Alt + L` or set brightness to the `UnlockBrightness` value.
