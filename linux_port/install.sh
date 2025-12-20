#!/bin/bash

# G-Helper Linux Installer

if [ "$EUID" -ne 0 ]
  then echo "Please run as root (sudo ./install.sh)"
  exit
fi

echo "Compiling..."
make clean && make
if [ $? -ne 0 ]; then
    echo "Compilation failed! Aborting."
    exit 1
fi

echo "Installing binary..."
cp roguex /usr/local/bin/roguex
chmod +x /usr/local/bin/roguex

echo "Installing icon..."
mkdir -p /usr/local/share/icons/hicolor/128x128/apps/
cp assets/icon.png /usr/local/share/icons/hicolor/128x128/apps/roguex.png

echo "Installing assets..."
mkdir -p /usr/local/share/roguex
cp assets/ROGueX.png /usr/local/share/roguex/ROGueX.png
cp assets/branding.png /usr/local/share/roguex/branding.png 2>/dev/null || true
cp assets/paypal.png /usr/local/share/roguex/paypal.png 2>/dev/null || true

echo "Installing desktop entry..."
cp roguex.desktop /usr/share/applications/roguex.desktop

echo "Installing permission rules (udev)..."
cp 99-roguex.rules /etc/udev/rules.d/99-roguex.rules
udevadm control --reload-rules
udevadm trigger

echo "Installing ACPI keybind handler..."
if [ -f roguex-acpi.sh ]; then
    cp roguex-acpi.sh /usr/local/bin/roguex-acpi.sh
    chmod +x /usr/local/bin/roguex-acpi.sh
    
    # Install ACPID event if acpid is available
    if [ -d /etc/acpi/events ]; then
        cp roguex-acpi-event /etc/acpi/events/roguex
        if systemctl is-active --quiet acpid 2>/dev/null; then
            systemctl restart acpid
            echo "  → ACPI handler installed and acpid restarted"
        else
            echo "  → ACPI event installed (start acpid to activate)"
        fi
    else
        echo "  → ACPID not found. Keybind handler not installed."
        echo "    Install with: sudo apt install acpid"
    fi
fi

echo "Applying immediate permissions (to avoid reboot)..."
chmod 666 /sys/class/leds/*/brightness 2>/dev/null
chmod 666 /sys/devices/platform/asus-nb-wmi/throttle_thermal_policy 2>/dev/null
chmod 666 /sys/devices/platform/asus-nb-wmi/kbd_rgb_mode 2>/dev/null
chmod 666 /sys/class/power_supply/BAT?/charge_control_end_threshold 2>/dev/null

echo "Done! You can now look for 'RogueX' in your app menu."
echo ""
echo "Fn Key Support: If acpid is installed, Fn+F5 will cycle fan modes."

