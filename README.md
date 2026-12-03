# Blue Battery

**See the battery of your Bluetooth devices on your Windows taskbar or as a small desktop widget.**
Native, modern, customizable and very lightweight: no Electron, no .NET, no runtime to install.

### [⬇ Download for Windows (BlueBattery.exe)](https://github.com/LordFaisal/Blue-Battery/releases/latest/download/BlueBattery.exe)

Linux: [`.deb` package](https://github.com/LordFaisal/Blue-Battery/releases/latest/download/blue-battery-linux-x86_64.deb) ·
[`.tar.gz` archive](https://github.com/LordFaisal/Blue-Battery/releases/latest/download/blue-battery-linux-x86_64.tar.gz) ·
[all releases](https://github.com/LordFaisal/Blue-Battery/releases)

> [!WARNING]
> **The Linux version has not been fully tested.** It has only been built and run in a container against a
> simulated Bluetooth service, never on a real Linux desktop or with real devices. We don't know whether it has
> bugs or works correctly there. The Windows version is the one used on real hardware.

| Floating list | Rings |
|---|---|
| ![List style](docs/list-dark.png) | ![Rings style](docs/rings-dark.png) |

| Taskbar strip | Settings |
|---|---|
| ![Taskbar strip](docs/taskbar-dark.png) | ![Settings](docs/settings-appearance-dark.png) |

*Screenshots use sample devices.*

## Very lightweight

| | Windows 11 | Linux (Ubuntu 24.04 container, virtual display) |
|---|---|---|
| Program size | about 330 KB, a single file | about 90 KB, uses system libraries |
| Memory when idle | about 3 MB committed, about 1 MB private working set | about 11 MB resident, 1.4 MB of it private dirty |
| Idle CPU | floating: 16 ms over 140 s; taskbar: 30–75 ms per minute | none measured over 20 s |

Measured on one PC; your numbers may differ a little. Using the settings panel or hovering the widget costs a
bit more while you do it. There are no busy loops: the app wakes on timers and Bluetooth events.

## Features

**Where it lives**
- **Taskbar strip** next to the system tray or at the left edge (Windows), draggable along the taskbar
- **Floating desktop widget** you can drag anywhere, kept on top or left on the desktop
- **Tray icon** showing the lowest battery, with a summary on hover (Windows)
- **Waybar module** output (Linux)

**What it shows**
- Battery percentage of connected Bluetooth devices
- Charging indicator where the device reports it
- DualSense and DualShock 4 controller battery
- Icons for headphones, speakers, mice, keyboards, controllers, phones, watches and pens
- Device names on hover when the taskbar strip hides them

**Customization**
- Three floating styles: **List**, **Rings** and **Compact**
- Themes: **Auto** (follows the system), **Dark**, **Light** and **Black**
- 8 accent colors
- Size, background opacity and corner radius sliders
- Show or hide device names and percentages
- Colors that follow the battery level
- Hide any device you don't care about, or also list disconnected ones

**Behavior**
- Low-battery notifications at 10, 15, 20 or 30 %
- Checks every 30 seconds, 1, 5 or 15 minutes, plus a **Refresh now** button showing the time of the last check
- Reacts to Bluetooth connect and disconnect events
- Start when you sign in
- Lock the widget's position
- Settings are saved automatically, and only one copy runs at a time

## Requirements

**To run on Windows**
- Windows 10 or 11, 64-bit (tested on Windows 11 only)
- A Bluetooth adapter, with your devices already paired in Windows
- Nothing else to install

**To run on Linux** (see the warning above)
- 64-bit x86 with glibc 2.35 or newer (for example Ubuntu 22.04 or later)
- BlueZ
- An X11 session, or Wayland with XWayland
- `libx11`, `libcairo2` and `libdbus-1` (the `.deb` pulls these in)

## Install

### Option 1: let your AI agent do it

Copy this whole block and paste it to your coding agent:

```text
Install Blue Battery (a Bluetooth device battery widget) from https://github.com/LordFaisal/Blue-Battery on this computer.

1. Read the README of that repository, then detect my operating system.
2. Download from the latest GitHub release (https://github.com/LordFaisal/Blue-Battery/releases/latest) only:
   - Windows: BlueBattery.exe
   - Debian/Ubuntu: blue-battery-linux-x86_64.deb
   - Other Linux: blue-battery-linux-x86_64.tar.gz
   Also download SHA256SUMS.txt and verify the file's checksum. Stop if it does not match.
3. Install it:
   - Windows: move BlueBattery.exe to %LOCALAPPDATA%\Programs\BlueBattery\ (if an older copy is running, run it with --quit first), create a Start menu shortcut, and start it.
   - Debian/Ubuntu: install the .deb with apt, then start blue-battery.
   - Other Linux: extract the archive into ~/.local/opt/blue-battery, make sure the libraries listed under Requirements are installed, then start blue-battery.
4. Ask me before enabling start at sign-in, before using sudo, and before changing anything else on the system.
5. On Linux, remind me that the Linux version has not been fully tested.
6. Tell me where you installed it and how to remove it.
```

### Option 2: do it yourself

**Windows:** download [BlueBattery.exe](https://github.com/LordFaisal/Blue-Battery/releases/latest/download/BlueBattery.exe),
put it in a folder you'll keep, and double-click it. The file isn't code-signed, so Windows SmartScreen may warn
you: choose **More info → Run anyway** if you trust it, or build it yourself.

**Debian / Ubuntu:**

```sh
wget https://github.com/LordFaisal/Blue-Battery/releases/latest/download/blue-battery-linux-x86_64.deb
sudo apt install ./blue-battery-linux-x86_64.deb
blue-battery
```

**Other Linux:**

```sh
wget https://github.com/LordFaisal/Blue-Battery/releases/latest/download/blue-battery-linux-x86_64.tar.gz
tar -xzf blue-battery-linux-x86_64.tar.gz
./blue-battery-linux-x86_64/blue-battery
```

**To remove it:** turn off **Start when I sign in**, quit the app, then delete the file (Windows) or run
`sudo apt remove blue-battery` (Debian/Ubuntu).

## Using it

**Windows:** by default it sits on the taskbar next to the tray.

- **Click** the strip or the tray icon for settings; **hover** the strip for device names.
- **Right-click** for the quick menu. **Drag** to move it. Middle-click the tray icon to hide the widget.
- Switch to **Floating widget** in settings for a desktop card (double-click it for settings).
- Move the `.exe` to its final folder before turning on **Start when I sign in**.
- `BlueBattery.exe --quit` closes it, `--demo` shows sample devices, and `BlueBattery.exe --list | Out-String` prints what it detects.

Windows 11 has no official taskbar-widget API. The strip is a separate window owned by the taskbar and placed
over it; nothing is injected into Explorer. It does not know where your app icons end, so with many pinned apps or
devices it can overlap them. Drag it, move it to the left edge, shrink it, or hide devices. Only the main
horizontal taskbar is supported.

**Linux:** double-click or right-click the widget for settings. On Wayland the compositor may ignore positioning
or "always on top". For a panel entry with Waybar:

```jsonc
"custom/bluebattery": {
  "exec": "blue-battery --waybar",
  "return-type": "json",
  "interval": 60
}
```

Settings are saved to `%APPDATA%\BlueBattery\config.ini` on Windows and `~/.config/blue-battery/config.ini` on Linux.

## Which devices report battery?

| Device | Windows | Linux |
|---|---|---|
| Headsets / earbuds that report battery over hands-free | expected | expected (BlueZ) |
| Bluetooth LE mice, keyboards etc. with the Battery Service | expected | expected (BlueZ) |
| DualSense | **tested** | expected (kernel driver) |
| DualShock 4 | expected | expected (kernel driver) |
| iPhone over Bluetooth | no: listed without a percentage in our test | not tried |
| Devices using a private protocol (for example separate AirPods bud levels) | no | no |

"Expected" means the code supports it but it has not been tried on that hardware. A device that reports nothing is
listed with a dash. Some Linux distributions only expose BlueZ battery data with `Experimental = true` in
`/etc/bluetooth/main.conf`.

**PlayStation controllers** report their level in steps of about 10 %, shown as the middle of the step
(5, 15, 25 … 95, 100 %). On Windows, to read it, the app asks the controller to send its full report format. It
stays that way until the controller reconnects, and a few old DirectInput-only games may not read it in that mode.
Turn off **PlayStation controller battery** if that affects you.

## Build from source

**Windows** (MinGW-w64 `g++` and CMake 3.16 or newer):

```powershell
.\build.ps1
.\build\BlueBattery.exe
```

**Linux:**

```sh
# Debian/Ubuntu
sudo apt install g++ cmake make pkg-config libx11-dev libcairo2-dev libdbus-1-dev
sh build.sh
./build-linux/blue-battery
```

Release downloads are built by [GitHub Actions](.github/workflows/release.yml) from a version tag.

```
src/core    device model, config, all drawing and settings UI (shared)
src/win     Win32 + GDI+ front end and device readers
src/linux   Xlib + Cairo front end, BlueZ and sysfs readers
```

## License

Copyright (C) 2026 LordFaisal. Original project: https://github.com/LordFaisal/Blue-Battery

Blue Battery is licensed under the [GNU General Public License version 3](LICENSE).
You may use, change and share it; if you share it, changed or not, you must do so
under the same license and make the source code available. An additional term
under section 7(b) requires keeping the author's name and the link to the
original project: see [NOTICE](NOTICE).
