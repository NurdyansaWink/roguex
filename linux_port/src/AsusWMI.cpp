#include "AsusWMI.h"
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>

// Paths based on standard asus-nb-wmi driver locations
// Note: Battery path might vary (BAT0/BAT1), using BAT0 for prototype
const std::string AsusWMI::THROTTLE_THERMAL_POLICY_PATH =
    "/sys/devices/platform/asus-nb-wmi/throttle_thermal_policy";
const std::string AsusWMI::CHARGE_CONTROL_END_THRESHOLD_PATH =
    "/sys/class/power_supply/BAT0/charge_control_end_threshold";
const std::string AsusWMI::KBD_BRIGHTNESS_PATH =
    "/sys/class/leds/asus::kbd_backlight/brightness";
const std::string AsusWMI::KBD_RGB_MODE_PATH =
    "/sys/devices/platform/asus-nb-wmi/kbd_rgb_mode";

bool AsusWMI::checkCompatibility() {
  return std::filesystem::exists(THROTTLE_THERMAL_POLICY_PATH);
}

int AsusWMI::readInt(const std::string &path) {
  std::ifstream file(path);
  int value = -1;
  if (file.is_open()) {
    file >> value;
  }
  return value;
}

bool AsusWMI::writeInt(const std::string &path, int value) {
  std::ofstream file(path);
  if (file.is_open()) {
    file << value;
    if (file.fail()) {
      std::cerr << "Error writing to " << path << ": " << strerror(errno)
                << std::endl;
      return false;
    }
    return true;
  } else {
    std::cerr << "Error opening " << path << ": " << strerror(errno)
              << std::endl;
    return false;
  }
}

int AsusWMI::getFanMode() { return readInt(THROTTLE_THERMAL_POLICY_PATH); }

bool AsusWMI::setFanMode(int mode) {
  // 0: Normal/Balanced
  // 1: Turbo
  // 2: Silent
  return writeInt(THROTTLE_THERMAL_POLICY_PATH, mode);
}

int AsusWMI::getChargeLimit() {
  return readInt(CHARGE_CONTROL_END_THRESHOLD_PATH);
}

bool AsusWMI::setChargeLimit(int limit) {
  return writeInt(CHARGE_CONTROL_END_THRESHOLD_PATH, limit);
}

int AsusWMI::getKbdBrightness() { return readInt(KBD_BRIGHTNESS_PATH); }

bool AsusWMI::setKbdBrightness(int value) {
  return writeInt(KBD_BRIGHTNESS_PATH, value);
}

int AsusWMI::getKbdMode() { return readInt(KBD_RGB_MODE_PATH); }

bool AsusWMI::setKbdMode(int mode) { return writeInt(KBD_RGB_MODE_PATH, mode); }

std::string AsusWMI::getBatteryInfo() {
  // Helper lambda to read file content
  auto read_file = [](const std::string &path) -> long {
    std::ifstream file(path);
    long val = 0;
    if (file >> val)
      return val;
    return 0;
  };

  long power_now = read_file("/sys/class/power_supply/BAT0/power_now"); // uW
  long energy_full = read_file("/sys/class/power_supply/BAT0/energy_full");
  long energy_design =
      read_file("/sys/class/power_supply/BAT0/energy_full_design");

  // Status
  std::ifstream statusFile("/sys/class/power_supply/BAT0/status");
  std::string status;
  statusFile >> status;

  double watts = power_now / 1000000.0;
  double health =
      (energy_design > 0) ? (100.0 * energy_full / energy_design) : 0.0;
  if (health > 100.0)
    health = 100.0;

  std::stringstream ss;
  ss.precision(1);
  ss << std::fixed;

  if (status == "Charging") {
    ss << "⚡ Chg: " << watts << "W";
  } else if (status == "Discharging") {
    ss << "🔋 Dis: " << watts << "W";
  } else {
    ss << "🔌  AC";
  }

  ss.precision(0);
  ss << " | Health: " << health << "%";

  return ss.str();
}

bool AsusWMI::isCharging() {
  try {
    std::ifstream file("/sys/class/power_supply/BAT0/status");
    if (!file.is_open())
      file.open("/sys/class/power_supply/BAT1/status");
    if (file.is_open()) {
      std::string status;
      std::getline(file, status);
      return (status == "Charging" || status == "Full" ||
              status == "Not charging");
    }
  } catch (...) {
  }
  return false;
}

int AsusWMI::getCPUTemp() {
  // Scan for k10temp or similar
  for (const auto &entry :
       std::filesystem::directory_iterator("/sys/class/hwmon")) {
    std::ifstream nameFile(entry.path() / "name");
    std::string name;
    if (nameFile >> name) {
      if (name == "k10temp" || name == "coretemp") { // AMD or Intel
        std::ifstream tempFile(entry.path() / "temp1_input");
        int temp;
        if (tempFile >> temp)
          return temp / 1000;
      }
    }
  }
  return -1;
}

int AsusWMI::getGPUTemp() {
  for (const auto &entry :
       std::filesystem::directory_iterator("/sys/class/hwmon")) {
    std::ifstream nameFile(entry.path() / "name");
    std::string name;
    if (nameFile >> name) {
      if (name == "amdgpu" || name == "nvidia") {
        std::ifstream tempFile(entry.path() / "temp1_input");
        int temp;
        if (tempFile >> temp)
          return temp / 1000;
      }
    }
  }
  return -1;
}
