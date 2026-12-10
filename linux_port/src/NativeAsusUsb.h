#ifndef NATIVE_ASUS_USB_H
#define NATIVE_ASUS_USB_H

#include <array>
#include <cstdint>
#include <string>
#include <vector>

struct HidAuraDevice {
  std::string devPath;
  uint16_t pid = 0;
};

enum class AnimeModel { GA401, GA402, GU604, STRIX };

struct AnimeModelSpec {
  AnimeModel model = AnimeModel::GA401;
  const char *name = "GA401";
  int maxCols = 33;
  int maxRows = 55;
  int ledCount = 1245;
  int updatePageLength = 410;
  int fullRows = 5;
  int ledStart = 1;
  int dyOffset = 0;
};

// Direct Linux hidraw keyboard Aura RGB driver (VID 0x0B05, Report ID 0x5D).
// Requires zero asusd/asusctl daemon; uses kernel /dev/hidraw* directly.
class NativeAuraHid {
public:
  static constexpr uint16_t ASUS_VID = 0x0B05;
  static constexpr uint8_t AURA_REPORT_ID = 0x5D;

  static std::vector<HidAuraDevice> findAuraDevices();
  static bool isAvailable();
  static std::vector<std::string> getSupportedModes();

  // Pure packet builders (64-byte HID Output/Feature report payload)
  static std::array<uint8_t, 64>
  buildAuraModePacket(uint8_t modeCode, uint8_t r, uint8_t g, uint8_t b,
                      uint8_t speedByte = 0xEB, bool mono = false);
  static std::array<uint8_t, 64> buildAuraSetPacket();
  static std::array<uint8_t, 64> buildAuraApplyPacket();
  static std::array<uint8_t, 64> buildAuraBrightnessPacket(int level);

  static bool applyAuraMode(const std::string &modeName,
                            const std::string &hexColor, std::string &errOut);
  static bool setBrightness(int level, std::string &errOut);
};

// Direct Linux USB/HIDRAW driver for ASUS AniMe Matrix (0x0B05:0x193B).
// Streams 640-byte HID Feature Report 0x5E packets via /dev/hidraw* or usbfs
// without asusd/asusctl or external libusb dependencies.
class NativeAnimeUsb {
public:
  static constexpr uint16_t ASUS_VID = 0x0B05;
  static constexpr uint16_t ANIME_PID = 0x193B;
  static constexpr uint8_t ANIME_REPORT_ID = 0x5E;
  static constexpr size_t PACKET_SIZE = 640;

  static AnimeModelSpec getModelSpec(AnimeModel model);
  static AnimeModelSpec detectModel();
  static bool isDevicePresent();

  // Pure protocol builders & diagonal-to-linear mapper (deterministic/testable)
  static std::array<uint8_t, PACKET_SIZE> buildWakeUpPacket();
  static std::array<uint8_t, PACKET_SIZE> buildBrightnessPacket(int level);
  static std::array<uint8_t, PACKET_SIZE> buildDisplayStatePacket(bool enable);
  static std::array<uint8_t, PACKET_SIZE>
  buildBuiltinsTogglePacket(bool enable);
  static std::array<uint8_t, PACKET_SIZE>
  buildBuiltinAnimPacket(uint8_t animByte);
  static std::vector<std::array<uint8_t, PACKET_SIZE>>
  buildPresentPackets(const std::vector<uint8_t> &ledBuf,
                      const AnimeModelSpec &spec);

  static std::vector<uint8_t>
  mapDiagonal74x36ToLinear(const std::vector<uint8_t> &frame74x36,
                           const AnimeModelSpec &spec);

  // Hardware control operations (safe to call from UI thread)
  static bool setDisplayEnabled(bool enable, std::string &errOut);
  static bool setBrightness(int level, std::string &errOut);
  static bool setBuiltinsEnabled(bool enable, std::string &errOut);
  static bool setBuiltinAnimation(const std::string &awakeAnim,
                                  std::string &errOut);
  static bool clearDisplay(std::string &errOut);

  // Direct in-RAM streaming playback (text, image, GIF)
  static void stopPlayback();
  static bool isPlaybackRunning();
  static bool playText(const std::string &text, int speedIdx, bool staticMode,
                       bool largeFont, int brightnessLevel,
                       std::string &errOut);
  static bool playImageFile(const std::string &path, int brightnessLevel,
                            std::string &errOut);
  static bool playGifFile(const std::string &path, int brightnessLevel,
                          std::string &errOut);
};

#endif
