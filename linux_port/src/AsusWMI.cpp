#include "AsusWMI.h"
#include "SystemCmd.h"
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <regex>
#include <sstream>

namespace fs = std::filesystem;

const std::string AsusWMI::THROTTLE_THERMAL_POLICY_PATH =
    "/sys/devices/platform/asus-nb-wmi/throttle_thermal_policy";
const std::string AsusWMI::PLATFORM_PROFILE_PATH =
    "/sys/firmware/acpi/platform_profile";
const std::string AsusWMI::KBD_BRIGHTNESS_PATH =
    "/sys/class/leds/asus::kbd_backlight/brightness";
const std::string AsusWMI::KBD_RGB_MODE_PATH =
    "/sys/devices/platform/asus-nb-wmi/kbd_rgb_mode";

bool AsusWMI::checkCompatibility() {
  return fs::exists(THROTTLE_THERMAL_POLICY_PATH) ||
         fs::exists(PLATFORM_PROFILE_PATH);
}

std::string AsusWMI::findBatteryPath() {
  static std::string cached;
  if (!cached.empty() && fs::exists(cached))
    return cached;

  const char *candidates[] = {"/sys/class/power_supply/BAT0",
                              "/sys/class/power_supply/BAT1",
                              "/sys/class/power_supply/BATT"};
  for (const char *p : candidates) {
    if (fs::exists(p)) {
      cached = p;
      return cached;
    }
  }

  std::error_code ec;
  for (const auto &entry :
       fs::directory_iterator("/sys/class/power_supply", ec)) {
    if (readString((entry.path() / "type").string()) == "Battery") {
      cached = entry.path().string();
      return cached;
    }
  }
  return "/sys/class/power_supply/BAT0";
}

std::string AsusWMI::findBacklightPath() {
  static std::string cached;
  if (!cached.empty() && fs::exists(cached))
    return cached;

  std::error_code ec;
  for (const auto &entry : fs::directory_iterator("/sys/class/backlight", ec)) {
    if (fs::exists(entry.path() / "brightness") &&
        fs::exists(entry.path() / "max_brightness")) {
      cached = entry.path().string();
      return cached;
    }
  }
  return "";
}

std::string AsusWMI::readString(const std::string &path) {
  std::ifstream file(path);
  std::string line;
  if (file.is_open() && std::getline(file, line)) {
    while (!line.empty() &&
           (line.back() == '\n' || line.back() == '\r' || line.back() == ' ')) {
      line.pop_back();
    }
  }
  return line;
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
    file.flush();
    if (file.fail()) {
      std::cerr << "Error writing to " << path << ": " << strerror(errno)
                << std::endl;
      return false;
    }
    return true;
  }
  return false;
}

bool AsusWMI::writeString(const std::string &path, const std::string &value) {
  std::ofstream file(path);
  if (file.is_open()) {
    file << value << "\n";
    file.flush();
    if (!file.fail())
      return true;
  }
  return false;
}

int AsusWMI::getFanMode() {
  int val = readInt(THROTTLE_THERMAL_POLICY_PATH);
  if (val >= 0)
    return val;
  std::string prof = readString(PLATFORM_PROFILE_PATH);
  if (prof == "performance")
    return 1;
  if (prof == "quiet" || prof == "low-power")
    return 2;
  if (prof == "balanced")
    return 0;
  return -1;
}

bool AsusWMI::setFanMode(int mode) {
  // Kernel asus-nb-wmi: 0 = Balanced, 1 = Turbo, 2 = Silent
  if (writeInt(THROTTLE_THERMAL_POLICY_PATH, mode))
    return true;
  int code = -1;
  SystemCmd::execArgv({"pkexec", "sh", "-c", "printf '%s\\n' \"$1\" > \"$2\"",
                       "_", std::to_string(mode), THROTTLE_THERMAL_POLICY_PATH},
                      &code);
  return code == 0;
}

bool AsusWMI::setPlatformProfileNative(int mode) {
  std::string prof = "balanced";
  if (mode == 1)
    prof = "performance";
  else if (mode == 2)
    prof = "quiet";

  if (fs::exists(PLATFORM_PROFILE_PATH)) {
    if (writeString(PLATFORM_PROFILE_PATH, prof))
      return true;
  }
  if (writeInt(THROTTLE_THERMAL_POLICY_PATH, mode))
    return true;

  // Permission fallback when udev rule has not been reloaded yet
  std::string target = fs::exists(PLATFORM_PROFILE_PATH)
                           ? PLATFORM_PROFILE_PATH
                           : THROTTLE_THERMAL_POLICY_PATH;
  std::string val =
      fs::exists(PLATFORM_PROFILE_PATH) ? prof : std::to_string(mode);
  int code = -1;
  SystemCmd::execArgv(
      {"pkexec", "sh", "-c", "printf '%s\\n' \"$1\" > \"$2\"", "_", val, target},
      &code);
  return code == 0;
}

std::string AsusWMI::getPlatformProfileName() {
  int m = getFanMode();
  if (m == 1)
    return "Performance";
  if (m == 2)
    return "Quiet";
  return "Balanced";
}

std::string AsusWMI::findFanCurveHwmon() {
  std::error_code ec;
  for (const auto &entry : fs::directory_iterator("/sys/class/hwmon", ec)) {
    if (readString((entry.path() / "name").string()) ==
        "asus_custom_fan_curve") {
      return entry.path().string();
    }
  }
  return "";
}

bool AsusWMI::hasNativeFanCurve() { return !findFanCurveHwmon().empty(); }

bool AsusWMI::getNativeFanCurve(int fanIndex, std::array<int, 8> &pctsOut,
                                bool &enabledOut) {
  std::string hw = findFanCurveHwmon();
  if (hw.empty() || (fanIndex != 1 && fanIndex != 2))
    return false;

  std::string prefix = hw + "/pwm" + std::to_string(fanIndex);
  int en = readInt(prefix + "_enable");
  if (en < 0)
    return false;
  enabledOut = (en == 1);

  for (int i = 0; i < 8; ++i) {
    int pwm = readInt(prefix + "_auto_point" + std::to_string(i + 1) + "_pwm");
    if (pwm < 0)
      return false;
    pctsOut[static_cast<size_t>(i)] =
        std::clamp(static_cast<int>(std::round(pwm * 100.0 / 255.0)), 0, 100);
  }
  return true;
}

bool AsusWMI::applyNativeFanCurve(const std::string &profile,
                                  const std::string &fanTarget,
                                  const std::array<int, 8> &pcts,
                                  std::string &errOut) {
  std::string hw = findFanCurveHwmon();
  if (hw.empty()) {
    errOut = "Kernel hwmon 'asus_custom_fan_curve' not present";
    return false;
  }

  // Kernel asus_custom_fan_curve applies to the currently active platform profile
  int desiredMode = 0;
  if (profile == "Performance" || profile == "Turbo")
    desiredMode = 1;
  else if (profile == "Quiet" || profile == "Silent")
    desiredMode = 2;

  if (getFanMode() != desiredMode) {
    setPlatformProfileNative(desiredMode);
  }

  constexpr std::array<int, 8> kTemps = {30, 40, 50, 60, 70, 80, 90, 100};
  std::array<int, 8> safe = pcts;
  for (size_t i = 0; i < 8; ++i) {
    safe[i] = std::clamp(safe[i], 0, 100);
    if (i > 0 && safe[i] < safe[i - 1])
      safe[i] = safe[i - 1];
  }
  safe[6] = std::max(safe[6], 60);
  safe[7] = std::max(safe[7], 80);

  std::vector<int> fans;
  if (fanTarget == "both" || fanTarget == "CPU + GPU") {
    fans = {1, 2};
  } else if (fanTarget == "gpu" || fanTarget == "GPU") {
    fans = {2};
  } else {
    fans = {1};
  }

  // Filter out non-existent pwm nodes (e.g. single-fan laptops)
  std::vector<int> validFans;
  for (int f : fans) {
    if (fs::exists(hw + "/pwm" + std::to_string(f) + "_enable"))
      validFans.push_back(f);
  }
  if (validFans.empty()) {
    errOut = "No matching pwm fan nodes in " + hw;
    return false;
  }

  bool directOk = true;
  for (int f : validFans) {
    std::string prefix = hw + "/pwm" + std::to_string(f);
    for (int i = 0; i < 8; ++i) {
      int pwm = std::clamp(
          static_cast<int>(std::round(safe[static_cast<size_t>(i)] * 2.55)), 0,
          255);
      if (!writeInt(prefix + "_auto_point" + std::to_string(i + 1) + "_temp",
                    kTemps[static_cast<size_t>(i)]) ||
          !writeInt(prefix + "_auto_point" + std::to_string(i + 1) + "_pwm",
                    pwm)) {
        directOk = false;
        break;
      }
    }
    if (!directOk || !writeInt(prefix + "_enable", 1)) {
      directOk = false;
      break;
    }
  }

  if (directOk)
    return true;

  // Batched pkexec fallback (single auth prompt if udev rules not yet active)
  std::ostringstream script;
  script << "set -e;";
  for (int f : validFans) {
    std::string prefix = hw + "/pwm" + std::to_string(f);
    for (int i = 0; i < 8; ++i) {
      int pwm = std::clamp(
          static_cast<int>(std::round(safe[static_cast<size_t>(i)] * 2.55)), 0,
          255);
      script << " printf '%d\\n' " << kTemps[static_cast<size_t>(i)] << " > '"
             << prefix << "_auto_point" << (i + 1) << "_temp';";
      script << " printf '%d\\n' " << pwm << " > '" << prefix << "_auto_point"
             << (i + 1) << "_pwm';";
    }
    script << " printf '1\\n' > '" << prefix << "_enable';";
  }

  int code = -1;
  std::string out =
      SystemCmd::execArgv({"pkexec", "sh", "-c", script.str()}, &code);
  if (code == 0)
    return true;
  errOut = (code == 126 || code == 127)
               ? "Authentication cancelled"
               : ("Native hwmon write failed: " + out);
  return false;
}

bool AsusWMI::resetNativeFanCurve(const std::string &profile,
                                  std::string &errOut) {
  std::string hw = findFanCurveHwmon();
  if (hw.empty()) {
    errOut = "Kernel hwmon 'asus_custom_fan_curve' not present";
    return false;
  }

  int desiredMode = 0;
  if (profile == "Performance" || profile == "Turbo")
    desiredMode = 1;
  else if (profile == "Quiet" || profile == "Silent")
    desiredMode = 2;

  if (getFanMode() != desiredMode) {
    setPlatformProfileNative(desiredMode);
  }

  bool ok = true;
  std::ostringstream script;
  script << "set -e;";
  for (int f : {1, 2}) {
    std::string enPath = hw + "/pwm" + std::to_string(f) + "_enable";
    if (!fs::exists(enPath))
      continue;
    if (!writeInt(enPath, 2))
      ok = false;
    script << " printf '2\\n' > '" << enPath << "';";
  }

  if (ok)
    return true;

  int code = -1;
  std::string out =
      SystemCmd::execArgv({"pkexec", "sh", "-c", script.str()}, &code);
  if (code == 0)
    return true;
  errOut = (code == 126 || code == 127) ? "Authentication cancelled" : out;
  return false;
}

int AsusWMI::getChargeLimit() {
  return readInt(findBatteryPath() + "/charge_control_end_threshold");
}

bool AsusWMI::setChargeLimit(int limit) {
  limit = std::clamp(limit, 40, 100);
  std::string path = findBatteryPath() + "/charge_control_end_threshold";
  if (writeInt(path, limit))
    return true;
  int code = -1;
  SystemCmd::execArgv({"pkexec", "sh", "-c", "printf '%s\\n' \"$1\" > \"$2\"",
                       "_", std::to_string(limit), path},
                      &code);
  return code == 0;
}

int AsusWMI::getKbdBrightness() { return readInt(KBD_BRIGHTNESS_PATH); }

bool AsusWMI::setKbdBrightness(int value) {
  value = std::clamp(value, 0, 3);
  return writeInt(KBD_BRIGHTNESS_PATH, value);
}

bool AsusWMI::hasKbdRgbSysfs() { return fs::exists(KBD_RGB_MODE_PATH); }

int AsusWMI::getKbdMode() {
  if (!hasKbdRgbSysfs())
    return -1;
  return readInt(KBD_RGB_MODE_PATH);
}

bool AsusWMI::setKbdMode(int mode) {
  if (!hasKbdRgbSysfs())
    return false;
  return writeInt(KBD_RGB_MODE_PATH, mode);
}

bool AsusWMI::isOnAC() {
  std::error_code ec;
  bool foundMains = false;
  for (const auto &entry :
       fs::directory_iterator("/sys/class/power_supply", ec)) {
    std::string type = readString((entry.path() / "type").string());
    if (type == "Mains" || type == "USB_PD" || type == "USB") {
      std::string onlinePath = (entry.path() / "online").string();
      if (fs::exists(onlinePath)) {
        foundMains = true;
        if (readInt(onlinePath) == 1)
          return true;
      }
    }
  }
  if (foundMains)
    return false;

  std::string status = readString(findBatteryPath() + "/status");
  return (status == "Charging" || status == "Full" || status == "Not charging");
}

bool AsusWMI::isCharging() { return isOnAC(); }

BatteryTelemetry AsusWMI::getBatteryTelemetry() {
  auto readLong = [](const std::string &path) -> long {
    std::ifstream file(path);
    long val = 0;
    if (file >> val)
      return val;
    return 0;
  };

  BatteryTelemetry t;
  std::string bat = findBatteryPath();
  t.onAC = isOnAC();
  t.percent = readInt(bat + "/capacity");
  t.status = readString(bat + "/status");

  long powerNow = readLong(bat + "/power_now");
  long energyNow = readLong(bat + "/energy_now");
  long energyFull = readLong(bat + "/energy_full");
  long energyDesign = readLong(bat + "/energy_full_design");
  long voltageNow = readLong(bat + "/voltage_now");

  t.watts = powerNow / 1000000.0;
  t.energyNowWh = energyNow / 1000000.0;
  t.energyFullWh = energyFull / 1000000.0;
  t.energyDesignWh = energyDesign / 1000000.0;
  t.voltageV = voltageNow / 1000000.0;
  t.healthPct =
      (energyDesign > 0) ? std::min(100.0, 100.0 * energyFull / energyDesign)
                         : 0.0;
  return t;
}

std::string AsusWMI::getBatteryInfo() {
  BatteryTelemetry t = getBatteryTelemetry();
  std::ostringstream ss;
  ss << std::fixed << std::setprecision(1);

  if (t.onAC) {
    ss << "AC " << (t.percent >= 0 ? std::to_string(t.percent) + "%" : "");
    if (t.status == "Charging" && t.watts > 0.1)
      ss << " (+" << t.watts << "W)";
  } else {
    ss << "Bat " << (t.percent >= 0 ? std::to_string(t.percent) + "%" : "")
       << " (-" << t.watts << "W)";
  }

  ss << std::setprecision(0);
  if (t.healthPct > 0.0)
    ss << " | Health: " << t.healthPct << "%";
  return ss.str();
}

int AsusWMI::getCPUTemp() {
  std::error_code ec;
  for (const auto &entry : fs::directory_iterator("/sys/class/hwmon", ec)) {
    std::string name = readString((entry.path() / "name").string());
    if (name == "k10temp" || name == "coretemp" || name == "zenpower") {
      int temp = readInt((entry.path() / "temp1_input").string());
      if (temp > 0)
        return temp / 1000;
    }
  }
  return -1;
}

int AsusWMI::getIGPUTemp() {
  std::error_code ec;
  for (const auto &entry : fs::directory_iterator("/sys/class/hwmon", ec)) {
    std::string name = readString((entry.path() / "name").string());
    if (name == "amdgpu" || name == "i915" || name == "xe") {
      int temp = readInt((entry.path() / "temp1_input").string());
      if (temp > 0)
        return temp / 1000;
    }
  }
  return -1;
}

std::string AsusWMI::getDGPUState() {
  std::error_code ec;
  for (const auto &entry : fs::directory_iterator("/sys/bus/pci/devices", ec)) {
    std::string vendor = readString((entry.path() / "vendor").string());
    std::string cls = readString((entry.path() / "class").string());
    if (vendor == "0x10de" &&
        (cls.rfind("0x0300", 0) == 0 || cls.rfind("0x0302", 0) == 0)) {
      std::string rt =
          readString((entry.path() / "power/runtime_status").string());
      if (rt == "suspended")
        return "Suspended";
      return "Active";
    }
  }
  return "None";
}

int AsusWMI::getDGPUTemp() {
  if (getDGPUState() == "Active") {
    int exitCode = -1;
    std::string out = SystemCmd::execArgv(
        {"nvidia-smi", "--query-gpu=temperature.gpu", "--format=csv,noheader"},
        &exitCode);
    if (exitCode == 0 && !out.empty()) {
      try {
        return std::stoi(out);
      } catch (...) {
      }
    }
  }

  std::error_code ec;
  for (const auto &entry : fs::directory_iterator("/sys/class/hwmon", ec)) {
    std::string name = readString((entry.path() / "name").string());
    if (name == "nvidia" || name == "nouveau") {
      int temp = readInt((entry.path() / "temp1_input").string());
      if (temp > 0)
        return temp / 1000;
    }
  }
  return -1;
}

int AsusWMI::getGPUTemp() {
  int dgpu = getDGPUTemp();
  if (dgpu > 0)
    return dgpu;
  return getIGPUTemp();
}

int AsusWMI::getCPUFanRPM() {
  std::error_code ec;
  for (const auto &entry : fs::directory_iterator("/sys/class/hwmon", ec)) {
    std::string name = readString((entry.path() / "name").string());
    if (name == "asus") {
      int rpm = readInt((entry.path() / "fan1_input").string());
      if (rpm >= 0)
        return rpm;
    }
  }
  return -1;
}

int AsusWMI::getGPUFanRPM() {
  std::error_code ec;
  for (const auto &entry : fs::directory_iterator("/sys/class/hwmon", ec)) {
    std::string name = readString((entry.path() / "name").string());
    if (name == "asus") {
      int rpm = readInt((entry.path() / "fan2_input").string());
      if (rpm >= 0)
        return rpm;
    }
  }
  return -1;
}

int AsusWMI::getCPUBoost() {
  const std::string amdPath = "/sys/devices/system/cpu/cpufreq/boost";
  if (fs::exists(amdPath))
    return readInt(amdPath);

  const std::string intelPath = "/sys/devices/system/cpu/intel_pstate/no_turbo";
  if (fs::exists(intelPath)) {
    int v = readInt(intelPath);
    return (v >= 0) ? (v == 0 ? 1 : 0) : -1;
  }
  return -1;
}

bool AsusWMI::setCPUBoost(bool enable, std::string &errOut) {
  std::string targetPath;
  int writeVal = enable ? 1 : 0;

  if (fs::exists("/sys/devices/system/cpu/cpufreq/boost")) {
    targetPath = "/sys/devices/system/cpu/cpufreq/boost";
  } else if (fs::exists("/sys/devices/system/cpu/intel_pstate/no_turbo")) {
    targetPath = "/sys/devices/system/cpu/intel_pstate/no_turbo";
    writeVal = enable ? 0 : 1;
  } else {
    errOut = "CPU boost sysfs node not found";
    return false;
  }

  if (writeInt(targetPath, writeVal))
    return true;

  // Fallback via pkexec when udev permission rule has not been reloaded yet
  int code = -1;
  std::string out = SystemCmd::execArgv(
      {"pkexec", "sh", "-c",
       "printf '%s\\n' \"$1\" > \"$2\"", "_", std::to_string(writeVal),
       targetPath},
      &code);
  if (code == 0)
    return true;
  errOut = (code == 126 || code == 127) ? "Authentication cancelled" : out;
  return false;
}

int AsusWMI::getScreenBrightnessPct() {
  if (SystemCmd::hasCommand("gdbus")) {
    int code = -1;
    std::string out = SystemCmd::execArgv(
        {"gdbus", "call", "--session", "--dest",
         "org.cinnamon.SettingsDaemon.Power", "--object-path",
         "/org/cinnamon/SettingsDaemon/Power", "--method",
         "org.cinnamon.SettingsDaemon.Power.Screen.GetPercentage"},
        &code);
    if (code == 0) {
      std::smatch m;
      if (std::regex_search(out, m, std::regex(R"((\d+))"))) {
        return std::clamp(std::stoi(m[1].str()), 0, 100);
      }
    }
  }

  std::string bl = findBacklightPath();
  if (!bl.empty()) {
    int cur = readInt(bl + "/brightness");
    int maxB = readInt(bl + "/max_brightness");
    if (cur >= 0 && maxB > 0) {
      return std::clamp(
          static_cast<int>(std::round(100.0 * cur / maxB)), 0, 100);
    }
  }
  return -1;
}

bool AsusWMI::setScreenBrightnessPct(int pct) {
  pct = std::clamp(pct, 5, 100);
  if (SystemCmd::hasCommand("gdbus")) {
    int code = -1;
    SystemCmd::execArgv(
        {"gdbus", "call", "--session", "--dest",
         "org.cinnamon.SettingsDaemon.Power", "--object-path",
         "/org/cinnamon/SettingsDaemon/Power", "--method",
         "org.cinnamon.SettingsDaemon.Power.Screen.SetPercentage",
         std::to_string(pct)},
        &code);
    if (code == 0)
      return true;
  }

  std::string bl = findBacklightPath();
  if (!bl.empty()) {
    int maxB = readInt(bl + "/max_brightness");
    if (maxB > 0) {
      int target = static_cast<int>(std::round(maxB * pct / 100.0));
      return writeInt(bl + "/brightness", std::clamp(target, 1, maxB));
    }
  }
  return false;
}

std::string AsusWMI::getHardwareModel() {
  std::string family = readString("/sys/class/dmi/id/product_family");
  std::string name = readString("/sys/class/dmi/id/product_name");
  if (!family.empty() && !name.empty()) {
    size_t pos = name.find('_');
    if (pos != std::string::npos)
      name = name.substr(0, pos);
    if (name.find(family) != std::string::npos)
      return name;
    return family + " (" + name + ")";
  }
  if (!name.empty())
    return name;
  return "ASUS ROG";
}
