#!/bin/bash
# RogueX ACPI Event Handler
# Handles ASUS-specific keys like Fn+F5, ROG Key

event=$1
action=$2

case "$event" in
    # Fn+F5 - Cycle fan modes
    "asus-nb-wmi" | "hotkey ASUS 00000021")
        # Toggle fan mode (Silent -> Balanced -> Turbo -> Silent)
        current=$(cat /sys/devices/platform/asus-nb-wmi/throttle_thermal_policy 2>/dev/null || echo 0)
        case $current in
            0) next=1; mode="Balanced" ;;  # Silent -> Balanced
            1) next=2; mode="Turbo" ;;     # Balanced -> Turbo
            *) next=0; mode="Silent" ;;    # Turbo -> Silent
        esac
        echo $next | sudo tee /sys/devices/platform/asus-nb-wmi/throttle_thermal_policy > /dev/null
        notify-send -a "RogueX" "Fan Mode" "Switched to $mode"
        ;;
    
    # ROG Key - Launch RogueX
    "asus-nb-wmi-ff31" | "hotkey ASUS 0000008A")
        if pgrep -x "roguex" > /dev/null; then
            # Already running - bring to front (wmctrl if available)
            wmctrl -a "RogueX" 2>/dev/null || true
        else
            roguex &
        fi
        ;;
        
    *)
        # Unknown event - log it
        logger "RogueX ACPI: Unknown event: $event"
        ;;
esac
