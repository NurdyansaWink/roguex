#ifndef ASUSWMI_H
#define ASUSWMI_H

#include <string>

class AsusWMI {
public:
  static bool checkCompatibility();
  static int getFanMode();
  static bool setFanMode(int mode);
  static int getChargeLimit();
  static bool setChargeLimit(int limit);

  // RGB Keyboard
  static int getKbdBrightness();
  static bool setKbdBrightness(int value); // 0-3
  static int
  getKbdMode(); // 0: Static, 1: Breathing, 2: Cycle, 3: Strobing (approx)
  static bool setKbdMode(int mode);

  static std::string getBatteryInfo();
  static bool isCharging();

  // Sensors
  static int getCPUTemp();
  static int getGPUTemp();

private:
  static const std::string THROTTLE_THERMAL_POLICY_PATH;
  static const std::string CHARGE_CONTROL_END_THRESHOLD_PATH;
  static const std::string KBD_BRIGHTNESS_PATH;
  static const std::string KBD_RGB_MODE_PATH;

  static int readInt(const std::string &path);
  static bool writeInt(const std::string &path, int value);
};

#endif
