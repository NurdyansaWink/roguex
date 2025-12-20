<p align="center">
  <img src="linux_port/assets/ROGueX.png" alt="RogueX Logo" width="200"/>
</p>

<h1 align="center">RogueX</h1>
<h3 align="center">🎮 Control Center for ASUS ROG Laptops on Linux</h3>

<p align="center">
  <img src="https://img.shields.io/badge/Platform-Linux-blue?logo=linux" alt="Platform"/>
  <img src="https://img.shields.io/badge/Language-C++-00599C?logo=cplusplus" alt="Language"/>
  <img src="https://img.shields.io/badge/GTK-3.0-4A86CF?logo=gnome" alt="GTK"/>
  <img src="https://img.shields.io/github/license/NurdyansaWink/roguex" alt="License"/>
  <img src="https://img.shields.io/github/v/release/NurdyansaWink/roguex?include_prereleases" alt="Release"/>
</p>

<p align="center">
  <a href="#-features">Features</a> •
  <a href="#-installation">Installation</a> •
  <a href="#-usage">Usage</a> •
  <a href="#-screenshots">Screenshots</a> •
  <a href="#-contributing">Contributing</a>
</p>

---

## 📖 About

**RogueX** is a lightweight, native GTK3/C++ utility designed to manage your ASUS ROG laptop's hardware features on Linux. It serves as a modern GUI frontend for `asusctl` and `supergfxctl`, providing a seamless experience similar to Armoury Crate — but **faster** and **lighter**.

> 💡 Originally forked from G-Helper, RogueX is a complete Linux-native rewrite with enhanced features and modern UI.

---

## ✨ Features

| Feature | Description |
|---------|-------------|
| 🚀 **Fan Profiles** | Switch between Silent, Balanced, and Turbo modes |
| 🌀 **Custom Fan Curves** | Visual editor with 8 temperature point sliders |
| 🎮 **GPU Mode Switcher** | Toggle Integrated, Hybrid, and VFIO modes |
| 🎹 **Lighting Control** | Keyboard brightness and RGB mode control |
| 🔋 **Battery Management** | Set charge limits (60-100%) to prolong battery health |
| 🖥️ **Display Control** | Switch screen refresh rates (60Hz / 120Hz / Auto) |
| 📊 **System Monitoring** | Real-time CPU/GPU temperature display |
| 🎬 **Anime Matrix** | Control ROG Anime Matrix display (if equipped) |
| 🧹 **System Tools** | Trash, thumbnail, and apt cache cleaner |
| ⚡ **Auto-Optimize** | Automatic optimization when on battery/charger |
| 🎮 **Auto Game Mode** | Switch to Turbo when games are detected |
| 🔄 **Auto-Update** | Built-in GitHub update checker |
| ⌨️ **Fn Key Support** | ACPI handler for Fn+F5 fan cycling |

---

## 📋 Requirements

### System Requirements
- **Linux Kernel**: 5.10+ (Recommended: 6.1+ for ROG laptops)
- **Desktop**: GNOME, KDE, XFCE, or any GTK3-compatible environment

### Dependencies
| Package | Purpose |
|---------|---------|
| `asusctl` | ASUS laptop control backend |
| `supergfxctl` | GPU switching (optional) |
| `libgtkmm-3.0-dev` | GTK3 C++ bindings |
| `build-essential` | Compiler toolchain |
| `acpid` | Fn key support (optional) |

---

## 📥 Installation

### Option 1: Download .deb Package (Recommended)

```bash
# Download the latest .deb package
wget https://github.com/NurdyansaWink/roguex/raw/main/roguex_1.0.0_amd64.deb

# Install
sudo dpkg -i roguex_1.0.0_amd64.deb

# Fix any missing dependencies
sudo apt install -f
```

### Option 2: Build from Source

```bash
# 1. Install build dependencies
sudo apt update
sudo apt install build-essential libgtkmm-3.0-dev git

# 2. Clone repository
git clone https://github.com/NurdyansaWink/roguex.git
cd roguex/linux_port

# 3. Compile and install
sudo ./install.sh
```

### ASUS Linux Tools (Required)

RogueX relies on `asusctl` for advanced features like **Anime Matrix**, **Custom Fan Curves**, and **RGB Modes**.
Basic features (Fan Profiles, Charge Limit) *may* work without it, but it is **highly recommended**.

1. **Install asusctl & supergfxctl**: Follow the guide at [asus-linux.org](https://asus-linux.org/guides/arch-guide/)
2. **Enable Services**:
   ```bash
   sudo systemctl enable --now asusd
   # If using supergfxctl:
   sudo systemctl enable --now supergfxd
   ```

### Post-Installation (Optional)

For Fn+F5 key support:
```bash
sudo apt install acpid
sudo systemctl enable --now acpid
sudo ./install.sh  # Re-run to install ACPI handler
```

---

## 🚀 Usage

### GUI Mode
Launch **RogueX** from your application menu or run:
```bash
roguex
```

### CLI Mode
```bash
roguex --help          # Show available options
roguex --toggle-fan    # Cycle fan modes (Silent → Balanced → Turbo)
roguex --battery       # Display battery stats
```

### Keyboard Shortcuts (with ACPID)
| Key | Action |
|-----|--------|
| `Fn + F5` | Cycle fan modes |
| `ROG Key` | Launch/focus RogueX |

---

## 📸 Screenshots

<table>
  <tr>
    <td align="center"><b>Dashboard</b></td>
    <td align="center"><b>Display</b></td>
    <td align="center"><b>Lighting</b></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/dashboard.png" width="280"/></td>
    <td><img src="docs/screenshots/display.png" width="280"/></td>
    <td><img src="docs/screenshots/lighting.png" width="280"/></td>
  </tr>
  <tr>
    <td align="center"><b>Tools</b></td>
    <td align="center"><b>Settings</b></td>
    <td align="center"><b>About</b></td>
  </tr>
  <tr>
    <td><img src="docs/screenshots/tools.png" width="280"/></td>
    <td><img src="docs/screenshots/settings.png" width="280"/></td>
    <td><img src="docs/screenshots/about.png" width="280"/></td>
  </tr>
</table>

---

## 🏗️ Project Structure

```
linux_port/
├── src/
│   ├── main.cpp          # Entry point
│   ├── MainWindow.cpp    # Main UI implementation
│   ├── MainWindow.h      # UI declarations
│   ├── AsusWMI.cpp/h     # WMI interface
│   ├── SystemCmd.cpp/h   # System commands
│   └── Config.cpp/h      # Configuration manager
├── assets/
│   ├── ROGueX.png        # Logo
│   ├── icon.png          # App icon
│   └── branding.png      # Branding image
├── Makefile              # Build configuration
├── install.sh            # Installation script
├── roguex.desktop        # Desktop entry
├── 99-roguex.rules       # Udev permission rules
├── roguex-acpi.sh        # Fn key handler script
└── roguex-acpi-event     # ACPID event config
```

---

## 🤝 Contributing

Contributions are welcome! Here's how you can help:

1. 🍴 Fork the repository
2. 🌿 Create a feature branch (`git checkout -b feature/amazing-feature`)
3. 💾 Commit your changes (`git commit -m 'Add amazing feature'`)
4. 📤 Push to the branch (`git push origin feature/amazing-feature`)
5. 🔃 Open a Pull Request

---

## 💖 Support the Project

If you find RogueX useful, consider supporting the developer:

<p align="center">
  <a href="https://paypal.me/nurdyansa">
    <img src="assets/paypal.png" alt="Donate via PayPal" width="150"/>
  </a>
</p>

<p align="center">
  <a href="https://paypal.me/nurdyansa">
    <img src="https://img.shields.io/badge/Donate-PayPal-blue?logo=paypal" alt="Donate"/>
  </a>
</p>

---

## 📜 License

This project is licensed under the **GPL-3.0 License** - see the [LICENSE](../LICENSE) file for details.

---

## 🙏 Credits

- **Author**: [Nurdyansa](mailto:nurdyansa@gmail.com)
- **Backend Tools**: [asus-linux.org](https://asus-linux.org)
- **Original Inspiration**: [G-Helper](https://github.com/seerge/g-helper) (Windows)

---

<p align="center">
  Made with ❤️ for the ASUS ROG Linux Community
</p>
