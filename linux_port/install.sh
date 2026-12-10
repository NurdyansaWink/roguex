#!/bin/bash
set -euo pipefail

if [ "$EUID" -ne 0 ]; then
    echo "Please run as root (sudo ./install.sh)"
    exit 1
fi

echo "Compiling RogueX v2.1.3 (Full Standalone / Auto-Hybrid)..."
make clean && make -j"$(nproc)"

echo "Installing binary..."
install -m 755 roguex /usr/local/bin/roguex

echo "Installing icon and assets..."
mkdir -p /usr/local/share/icons/hicolor/128x128/apps /usr/local/share/roguex
install -m 644 assets/icon.png /usr/local/share/icons/hicolor/128x128/apps/roguex.png
install -m 644 assets/ROGueX.png /usr/local/share/roguex/ROGueX.png
[ -f assets/branding.png ] && install -m 644 assets/branding.png /usr/local/share/roguex/branding.png
[ -f assets/paypal.png ] && install -m 644 assets/paypal.png /usr/local/share/roguex/paypal.png
install -m 644 assets/theme-light.css /usr/local/share/roguex/theme-light.css
install -m 644 assets/theme-dark.css /usr/local/share/roguex/theme-dark.css
[ -f roguex-autostart.desktop ] && install -m 644 roguex-autostart.desktop /usr/local/share/roguex/roguex-autostart.desktop

echo "Installing desktop entry..."
install -m 644 roguex.desktop /usr/share/applications/roguex.desktop
update-desktop-database 2>/dev/null || true

echo "Installing udev permission rules (Standalone WMI + hwmon + Aura HID + AniMe USB)..."
install -m 644 99-roguex.rules /etc/udev/rules.d/99-roguex.rules
udevadm control --reload-rules 2>/dev/null || true
udevadm trigger --subsystem-match=hidraw --subsystem-match=usb --subsystem-match=hwmon --subsystem-match=leds --subsystem-match=power_supply --subsystem-match=platform --subsystem-match=backlight --subsystem-match=cpu 2>/dev/null || true

echo "Installing ACPI hotkey handler..."
if [ -f roguex-acpi.sh ]; then
    install -m 755 roguex-acpi.sh /usr/local/bin/roguex-acpi.sh
    if [ -d /etc/acpi/events ]; then
        install -m 644 roguex-acpi-event /etc/acpi/events/roguex
        if systemctl is-active --quiet acpid 2>/dev/null; then
            systemctl restart acpid
        fi
    fi
fi

echo "Applying immediate sysfs & hwmon permissions..."
chmod 666 /sys/class/leds/*kbd_backlight/brightness 2>/dev/null || true
chmod 666 /sys/devices/platform/asus-nb-wmi/throttle_thermal_policy 2>/dev/null || true
chmod 666 /sys/devices/platform/asus-nb-wmi/kbd_rgb_mode 2>/dev/null || true
chmod 666 /sys/firmware/acpi/platform_profile 2>/dev/null || true
chmod 666 /sys/class/power_supply/BAT?/charge_control_end_threshold 2>/dev/null || true
chmod 666 /sys/class/backlight/*/brightness 2>/dev/null || true
chmod 666 /sys/devices/system/cpu/cpufreq/boost 2>/dev/null || true
chmod 666 /sys/devices/system/cpu/intel_pstate/no_turbo 2>/dev/null || true
for hw in /sys/class/hwmon/hwmon*; do
    if [ -f "$hw/name" ] && [ "$(cat "$hw/name" 2>/dev/null)" = "asus_custom_fan_curve" ]; then
        chmod 666 "$hw"/pwm*_enable "$hw"/pwm*_auto_point* 2>/dev/null || true
    fi
done

echo "RogueX v2.1.3 installed successfully (zero asusd/asusctl required)."
