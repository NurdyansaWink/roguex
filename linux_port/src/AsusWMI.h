#ifndef ASUSWMI_H
#define ASUSWMI_H

#include <array>
#include <string>

struct BatteryTelemetry {
  bool onAC = false;
  int percent = -1;
  double watts = 0.0;
  double energyNowWh = 0.0;
  double energyFullWh = 0.0;
  double energyDesignWh = 0.0;
  double healthPct = 0.0;
  double voltageV = 0.0;
  std::string status;
};

class AsusWMI {
public:
  static bool checkCompatibility();

  // Performance / Thermal policy: 0 = Balanced, 1 = Turbo, 2 = Silent
  static int getFanMode();
  static bool setFanMode(int mode);
  static bool setPlatformProfileNative(int mode);
  static std::string getPlatformProfileName();

  // Native kernel hwmon custom fan curves (asus_custom_fan_curve)
  static std::string findFanCurveHwmon();
  static bool hasNativeFanCurve();
  static bool getNativeFanCurve(int fanIndex, std::array<int, 8> &pctsOut,
                                bool &enabledOut);
  static bool applyNativeFanCurve(const std::string &profile,
                                  const std::string &fanTarget,
                                  const std::array<int, 8> &pcts,
                                  std::string &errOut);
  static bool resetNativeFanCurve(const std::string &profile,
                                  std::string &errOut);

  // Battery charge limit (40-100%)
  static int getChargeLimit();
  static bool setChargeLimit(int limit);

  // Keyboard backlight & legacy WMI RGB
  static int getKbdBrightness();
  static bool setKbdBrightness(int value); // 0-3
  static bool hasKbdRgbSysfs();
  static int getKbdMode();
  static bool setKbdMode(int mode);

  // Power & Battery telemetry
  static BatteryTelemetry getBatteryTelemetry();
  static std::string getBatteryInfo();
  static bool isOnAC();
  static bool isCharging();

  // Thermal & Fan RPM sensors (-1 if unavailable)
  static int getCPUTemp();
  static int getIGPUTemp();
  static int getDGPUTemp();
  static int getGPUTemp();
  static int getCPUFanRPM();
  static int getGPUFanRPM();
  static std::string getDGPUState(); // "Active", "Suspended", or "None"

  // CPU Turbo Boost (-1 if unsupported, 0 = Off, 1 = On)
  static int getCPUBoost();
  static bool setCPUBoost(bool enable, std::string &errOut);

  // Internal Screen Brightness (0-100%, -1 if unavailable)
  static int getScreenBrightnessPct();
  static bool setScreenBrightnessPct(int pct);

  // Hardware model string from DMI
  static std::string getHardwareModel();

private:
  static const std::string THROTTLE_THERMAL_POLICY_PATH;
  static const std::string PLATFORM_PROFILE_PATH;
  static const std::string KBD_BRIGHTNESS_PATH;
  static const std::string KBD_RGB_MODE_PATH;

  static std::string findBatteryPath();
  static std::string findBacklightPath();
  static int readInt(const std::string &path);
  static bool writeInt(const std::string &path, int value);
  static bool writeString(const std::string &path, const std::string &value);
  static std::string readString(const std::string &path);
};

#endif
