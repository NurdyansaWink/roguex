<p align="center">
  <img src="linux_port/assets/ROGueX.png" alt="RogueX Logo" width="140"/>
</p>

# RogueX

Native C++17 / GTK3 hardware control center for ASUS ROG laptops on Linux.

RogueX v2.1.3 operates in **Full Standalone (Auto-Hybrid)** mode: every core feature runs directly against Linux kernel interfaces (`asus-nb-wmi`, `hwmon`, `/dev/hidraw*`, and `usbfs`) with **zero `asusd` or `asusctl` installation required**. If `asusd` is already running on a machine, RogueX automatically cooperates via `asusctl` to avoid USB contention.

## Screenshots

<table>
  <tr>
    <td align="center"><b>Overview (Dark)</b></td>
    <td align="center"><b>Overview (Light)</b></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/v2_overview_dark.png" alt="RogueX Overview Dark Mode" width="460"/></td>
    <td><img src="docs/screenshots/v2_overview_light.png" alt="RogueX Overview Light Mode" width="460"/></td>
  </tr>
  <tr>
    <td align="center"><b>Fan &amp; Thermal (Interactive Cairo Curve)</b></td>
    <td align="center"><b>Lighting &amp; AniMe Matrix Studio</b></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/v2_thermal_dark.png" alt="RogueX Fan and Thermal Curve" width="460"/></td>
    <td><img src="docs/screenshots/v2_lighting_dark.png" alt="RogueX Lighting and AniMe Matrix Studio" width="460"/></td>
  </tr>
  <tr>
    <td align="center"><b>Display &amp; GPU Switcher</b></td>
    <td align="center"><b>System, Autostart &amp; Backend Diagnostics</b></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/v2_display_light.png" alt="RogueX Display and GPU" width="460"/></td>
    <td><img src="docs/screenshots/v2_system_light.png" alt="RogueX System and Settings" width="460"/></td>
  </tr>
</table>

## Architecture

```mermaid
flowchart LR
    UI["RogueX GTK3 + Cairo UI"] --> Router{"Auto-Hybrid Router"}
    Router -->|"asusd active"| Asusd["asusctl / D-Bus"]
    Router -->|"Standalone (no asusd)"| Native["Native Kernel & USB Drivers"]
    Native --> WMI["asus-nb-wmi / platform_profile / BAT0"]
    Native --> Hwmon["hwmon asus_custom_fan_curve"]
    Native --> Hid["/dev/hidraw* Aura RGB 0x0B05:0x5D"]
    Native --> Usb["hidraw / usbfs AniMe Matrix 0x0B05:0x193B"]
```

## Features

| Feature | Standalone Backend (No `asusd`) | Hybrid Backend (`asusd` Active) |
|---|---|---|
| Performance Profiles (Silent / Balanced / Turbo) | `/sys/firmware/acpi/platform_profile` + `asus-nb-wmi` | `asusctl profile -P` |
| Interactive 8-Point Custom Fan Curves | `hwmon` (`asus_custom_fan_curve` sysfs) | `asusctl fan-curve` |
| Battery Charge Limit (40-100%) | `BAT*/charge_control_end_threshold` | `BAT*/charge_control_end_threshold` |
| One-Shot 100% Charge + Auto-Restore | Native battery telemetry watcher | `asusctl -o` |
| Keyboard Brightness & Aura RGB | Direct `/dev/hidraw*` (`0x0B05`, Report ID `0x5D`) | `asusctl aura` |
| AniMe Matrix Studio (Text, GIF, Image, Built-ins) | Direct USB `0x0B05:0x193B` (640-byte `0x5E` packets, in-RAM streaming) | `asusctl anime` |
| Display Refresh Rate & Brightness | `xrandr` + Cinnamon D-Bus / `backlight` sysfs | `xrandr` + Cinnamon D-Bus / `backlight` sysfs |
| GPU Mode Switcher (Optional) | `prime-select`, `envycontrol`, or `supergfxctl` | `supergfxctl` / `envycontrol` / `prime-select` |
| Boot Restore & Tray Automation | `--minimized` + XDG autostart (`~/.config/autostart/roguex.desktop`) | Same |

## Performance Benchmarks

Measured on **ASUS ROG Zephyrus G14 GA401II** (Ryzen 7 4800HS, GTX 1650 Ti, Linux Mint 22.3, Kernel `6.8.0-124-generic`, X11 Cinnamon):

| Workload | Legacy Polling | RogueX v2.1.3 |
|---|---|---|
| Display refresh rate check in 2.5s telemetry loop | `2x xrandr --query` (`15.4 ms` + X11 RandR probe stutter) | `0x` (cached via `xrandr --current`) |
| Auto Game Mode 6-process check | `6x pgrep -x` (`~234 ms` blocking) | Native `/proc/*/comm` (`11.5 ms`, `0` forks; timer disconnected when OFF) |
| NVIDIA dGPU temperature polling | Sync `nvidia-smi` (`42 ms` blocking every 2.5s) | Async worker every `~7.5s` (visible & dGPU active only) |
| Overview / System page steady-state CPU (4s delta) | `0.50%` CPU | `0.25%` CPU (`75.9 MB` RSS) |
| AniMe Matrix live preview CPU (Lighting page, 4s delta) | `9.50%` CPU (`~1,400` Cairo fills/frame @ 120ms) | `4.00%` CPU (cached offscreen backdrop + 3 batched fills @ 180ms; `0%` off-page) |
| Idle CPU & RAM while hidden in System Tray (4s delta) | Continuous polling + 5 subprocesses | `0.00%` CPU (`0.0 ms`), `54.0 MB` RSS, `0` subprocesses |

## Requirements

- **Linux Kernel:** 5.15+ (6.1+ recommended for `asus_custom_fan_curve` and `platform_profile`).
- **Runtime Dependency:** `libgtkmm-3.0-1v5` (or `libgtkmm-3.0-1t64` on Ubuntu 24.04 / Linux Mint 22+).
- **Optional:** `imagemagick` (for custom image/GIF decoding on AniMe Matrix), `acpid` (for Fn+F5 and ROG hardware hotkeys), `supergfxctl` / `envycontrol` / `prime-select` (for GPU mode switching).
- **`asusd` / `asusctl`:** Not required.

## Installation

### Option 1: Debian / Ubuntu / Linux Mint / Pop!_OS Package

```bash
sudo apt install ./roguex_2.1.3_amd64.deb
```

The package automatically installs:
- `/usr/local/bin/roguex` and `/usr/local/bin/roguex-acpi.sh`
- `/etc/udev/rules.d/99-roguex.rules` (non-root permissions for WMI, `hwmon` fan curves, Aura `hidraw`, and AniMe USB `0x193B`)
- Desktop launcher and Light/Dark GTK3 CSS themes in `/usr/local/share/roguex/`

### Option 2: Build from Source

```bash
sudo apt update
sudo apt install build-essential libgtkmm-3.0-dev pkg-config
cd linux_port
sudo ./install.sh
```

## Usage

### GUI & Autostart

```bash
roguex                   # Launch GUI
roguex --minimized       # Start in system tray and restore saved hardware state
roguex --standalone      # Force Native Standalone backend even if asusd is installed
roguex --theme dark      # Force Dark or Light theme on startup
```

### CLI

```bash
roguex --status                        # Show active backend & detected native hardware
roguex --toggle-fan                    # Cycle Silent -> Balanced -> Turbo
roguex --battery                       # Print battery power and health telemetry
roguex --anime-text "ROG G14"          # Stream scrolling text to AniMe Matrix
roguex --anime-text "ROG" --static     # Display centered static text on AniMe Matrix
```

## Project Structure

```text
linux_port/
├── src/
│   ├── main.cpp                  # CLI flags, single-instance Gtk::Application, --minimized
│   ├── MainWindow.{h,cpp}        # 5-page sidebar UI, tray lifecycle, boot restore
│   ├── TelemetryWidgets.{h,cpp}  # Cairo fan curve editor, thermal sparkline, AniMe preview
│   ├── NativeAsusUsb.{h,cpp}     # Direct Linux hidraw Aura RGB & USB/usbfs AniMe Matrix
│   ├── AnimeTextRenderer.{h,cpp} # 5x7 bitmap font, GA401 diagonal mask, GIF89a encoder
│   ├── AsusWMI.{h,cpp}           # WMI, platform_profile, hwmon fan curves, sensors, battery
│   ├── SystemCmd.{h,cpp}         # Auto-Hybrid router, multi-GPU switcher, maintenance tools
│   └── Config.{h,cpp}            # XDG config store (~/.config/roguex/config.ini)
├── assets/                       # Icons, Light/Dark CSS themes
├── 99-roguex.rules               # Non-root udev rules (WMI, hwmon, hidraw, USB 0b05:193b)
├── roguex-acpi.sh                # Auto-Hybrid Fn+F5 & ROG key handler
├── roguex-autostart.desktop      # Tray autostart entry
├── Makefile
└── install.sh
```

## License

Licensed under the GPL-3.0 License. See [LICENSE](LICENSE).

## Credits

- **Author:** Nurdyansa (`nurdyansa@gmail.com`)
- **Hardware Protocol Reference:** [G-Helper](https://github.com/seerge/g-helper) and [asus-linux](https://asus-linux.org)
