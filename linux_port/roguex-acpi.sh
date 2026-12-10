#!/bin/bash
# RogueX ACPI Event Handler (v2.1.0 Auto-Hybrid: works with or without asusd)
# Handles ASUS-specific hotkeys (Fn+F5 fan cycle, ROG Key) from acpid (root).

event="$1"

find_desktop_user() {
    local user
    user=$(loginctl list-sessions --no-legend 2>/dev/null | awk '$1 != "" {print $3; exit}')
    if [ -z "$user" ]; then
        user=$(who | awk 'NR==1 {print $1}')
    fi
    echo "$user"
}

run_as_desktop_user() {
    local user uid runtime_dir
    user=$(find_desktop_user)
    [ -z "$user" ] && return 1
    uid=$(id -u "$user" 2>/dev/null) || return 1
    runtime_dir="/run/user/$uid"

    sudo -u "$user" \
        DISPLAY=":0" \
        XDG_RUNTIME_DIR="$runtime_dir" \
        DBUS_SESSION_BUS_ADDRESS="unix:path=$runtime_dir/bus" \
        "$@"
}

case "$event" in
    # Fn+F5 - Cycle fan modes (asus-nb-wmi: 2=Silent, 0=Balanced, 1=Turbo)
    "asus-nb-wmi" | "hotkey ASUS 00000021")
        if command -v asusctl >/dev/null 2>&1 && systemctl is-active --quiet asusd 2>/dev/null; then
            asusctl profile -n >/dev/null 2>&1
            mode=$(asusctl profile -p 2>/dev/null | awk '/Active profile/ {print $NF}')
            [ -z "$mode" ] && mode="Switched"
        else
            current=$(cat /sys/devices/platform/asus-nb-wmi/throttle_thermal_policy 2>/dev/null || echo 0)
            case "$current" in
                2) next=0; prof="balanced"; mode="Balanced" ;;
                0) next=1; prof="performance"; mode="Turbo" ;;
                *) next=2; prof="quiet"; mode="Silent" ;;
            esac
            if [ -w /sys/firmware/acpi/platform_profile ]; then
                echo "$prof" > /sys/firmware/acpi/platform_profile 2>/dev/null
            else
                echo "$next" > /sys/devices/platform/asus-nb-wmi/throttle_thermal_policy 2>/dev/null
            fi
        fi
        run_as_desktop_user notify-send -a "RogueX" "Fan Mode" "Switched to $mode" 2>/dev/null || true
        ;;

    # ROG Key - Launch or focus RogueX as desktop user (never as root)
    "asus-nb-wmi-ff31" | "hotkey ASUS 0000008A")
        if pgrep -x "roguex" >/dev/null; then
            run_as_desktop_user /usr/local/bin/roguex >/dev/null 2>&1 &
        else
            run_as_desktop_user /usr/local/bin/roguex >/dev/null 2>&1 &
        fi
        ;;

    *)
        logger "RogueX ACPI: Unhandled event: $event"
        ;;
esac
