# RogueX 🥷
**Control Center for ASUS ROG Laptops on Linux**

RogueX (formerly G-Helper Linux) is a lightweight, native C++ utility designed to manage your ASUS ROG laptop's hardware features on Linux. It serves as a GUI frontend for `asusctl` and `supergfxctl`, providing a seamless experience similar to Armoury Crate but faster and lighter.

## ✨ Features
- **🚀 Fan Profiles**: Switch between Silent, Balanced, and Turbo modes.
- **🎮 GPU Mode Switcher**: Toggle between Integrated, Hybrid, and VFIO modes (requires `supergfxctl`).
- **🎹 Lighting Control**: Adjust keyboard brightness (Off/Low/Med/High) and toggle RGB modes.
- **🔋 Battery Management**: Set charge limits to prolong battery health.
- **🖥️ Display Control**: Switch screen refresh rates (60Hz / Max).
- **🧹 System Tools**: Integrated trash, thumbnail, and apt cache cleaner.
- **⚡ Automation**: Auto-Game Mode and Auto-Optimize for battery life.
- **🔄 Auto-Update**: Built-in git update checker.

## 🛠️ Requirements
Before installing, ensure you have the ASUS Linux drivers and utilities installed:
- **Kernel**: 5.10+ (Recommended 6.1+ for ROG laptops)
- **Utilities**: `asusctl`, `supergfxctl`
- **Dependencies**: `libgtkmm-3.0-dev`, `build-essential`, `git`

## 📥 Installation

1. **Install Dependencies** (Ubuntu/Debian):
   ```bash
   sudo apt update
   sudo apt install build-essential libgtkmm-3.0-dev git
   ```

2. **Clone & Install**:
   ```bash
   # Clone repository (if you haven't already)
   # git clone https://github.com/your-repo/roguex.git
   
   cd linux_port
   sudo ./install.sh
   ```
   The script will compile the application, install the `roguex` binary to `/usr/local/bin`, set up the desktop entry, and configure permissions.

## 🚀 Usage
- Launch **RogueX** from your application menu.
- Or run from terminal:
  ```bash
  roguex
  ```
- **CLI Options**:
  - `roguex --toggle-fan` : Cycle through fan modes (useful for keybinds)
  - `roguex --battery` : Show battery info popup

## 🤝 Credits
- **Author**: Nurdyansa (nurdyansa@gmail.com)
- **Backend**: Powered by [asus-linux.org](https://asus-linux.org) tools.
- **Donations**: [PayPal](https://paypal.me/nurdyansa)

## 📜 License
This project is open source. Feel free to contribute!
