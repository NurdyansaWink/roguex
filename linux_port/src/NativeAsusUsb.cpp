#include "NativeAsusUsb.h"
#include "AnimeTextRenderer.h"
#include "AsusWMI.h"
#include "Config.h"
#include "SystemCmd.h"
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <linux/hidraw.h>
#include <linux/usbdevice_fs.h>
#include <mutex>
#include <sstream>
#include <sys/ioctl.h>
#include <thread>
#include <unistd.h>

namespace fs = std::filesystem;

namespace {

// Supported ASUS ROG/TUF/Flow/Ally USB Aura HID product IDs (VID 0x0B05)
constexpr std::array<uint16_t, 18> kAuraPids = {
    0x1a30, 0x1854, 0x1869, 0x1866, 0x19b6, 0x1822,
    0x1837, 0x184a, 0x183d, 0x8502, 0x1807, 0x17e0,
    0x18c6, 0x1abe, 0x1b4c, 0x1b6e, 0x1b2c, 0x8854,
};

bool isSupportedAuraPid(uint16_t pid) {
  return std::find(kAuraPids.begin(), kAuraPids.end(), pid) != kAuraPids.end();
}

std::string readSysfsLine(const fs::path &p) {
  std::ifstream f(p);
  std::string line;
  if (f.is_open() && std::getline(f, line)) {
    while (!line.empty() &&
           (line.back() == '\n' || line.back() == '\r' || line.back() == ' ')) {
      line.pop_back();
    }
  }
  return line;
}

bool parseHidrawVidPid(const fs::path &hidrawSysDir, uint16_t &vidOut,
                       uint16_t &pidOut) {
  std::ifstream f(hidrawSysDir / "device/uevent");
  if (!f.is_open())
    return false;

  std::string line;
  while (std::getline(f, line)) {
    if (line.rfind("HID_ID=", 0) == 0) {
      unsigned int bus = 0, vid = 0, pid = 0;
      if (std::sscanf(line.c_str() + 7, "%x:%x:%x", &bus, &vid, &pid) == 3) {
        vidOut = static_cast<uint16_t>(vid);
        pidOut = static_cast<uint16_t>(pid);
        return true;
      }
    }
  }
  return false;
}

bool descriptorContainsReportId(const fs::path &hidrawSysDir,
                                uint8_t reportId) {
  std::ifstream f(hidrawSysDir / "device/report_descriptor", std::ios::binary);
  if (!f.is_open())
    return false;
  std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)),
                             std::istreambuf_iterator<char>());
  for (size_t i = 0; i + 1 < bytes.size(); ++i) {
    // HID Global Item tag 0x85 = Report ID (1 byte payload)
    if (bytes[i] == 0x85 && bytes[i + 1] == reportId)
      return true;
  }
  return false;
}

bool parseHexColor(const std::string &hex, uint8_t &r, uint8_t &g, uint8_t &b) {
  std::string clean = hex;
  if (!clean.empty() && clean.front() == '#')
    clean.erase(clean.begin());
  if (clean.size() != 6)
    return false;
  for (char c : clean) {
    if (!std::isxdigit(static_cast<unsigned char>(c)))
      return false;
  }
  r = static_cast<uint8_t>(std::stoul(clean.substr(0, 2), nullptr, 16));
  g = static_cast<uint8_t>(std::stoul(clean.substr(2, 2), nullptr, 16));
  b = static_cast<uint8_t>(std::stoul(clean.substr(4, 2), nullptr, 16));
  return true;
}

bool sendAuraReport(int fd, const std::array<uint8_t, 64> &pkt) {
  // Primary path: 64-byte HID Output Report (matches 0x5D Output 0x91 descriptor)
  ssize_t n = write(fd, pkt.data(), pkt.size());
  if (n == static_cast<ssize_t>(pkt.size()))
    return true;

  // Fallback: 64-byte HID Feature Report (matches 0x5D Feature 0xB1 descriptor)
  std::array<uint8_t, 64> copy = pkt;
  if (ioctl(fd, HIDIOCSFEATURE(copy.size()), copy.data()) >= 0)
    return true;

  return false;
}

// =========================================================================
// AniMe Matrix Geometry Helpers (GA401 / GA402 / GU604 / STRIX)
// =========================================================================

int animeFirstX(const AnimeModelSpec &s, int y) {
  if (s.model == AnimeModel::GA401 && y < 5 && (y % 2) == 0)
    return 1;
  if (s.model == AnimeModel::GU604 && y < 9 && (y % 2) == 0)
    return 1;
  return static_cast<int>(std::ceil(std::max(0, y - s.fullRows) / 2.0));
}

int animeWidth(const AnimeModelSpec &s, int y) {
  switch (s.model) {
  case AnimeModel::GA401:
    return 33;
  case AnimeModel::GU604:
    return 39;
  case AnimeModel::STRIX:
    return 1 + y / 2;
  case AnimeModel::GA402:
  default:
    return 34;
  }
}

int animePitch(const AnimeModelSpec &s, int y) {
  if (s.model == AnimeModel::GA401) {
    if (y == 0 || y == 2 || y == 4)
      return 33;
    if (y == 1 || y == 3)
      return 35;
    return 36 - y / 2;
  }
  if (s.model == AnimeModel::GU604) {
    if (y >= 0 && y <= 8 && (y % 2) == 0)
      return 38;
    if (y >= 1 && y <= 9 && (y % 2) == 1)
      return 39;
  }
  return animeWidth(s, y) - animeFirstX(s, y);
}

// =========================================================================
// AniMe Matrix Transport (hidraw primary, usbfs fallback)
// =========================================================================

struct AnimeUsbHandle {
  int fd = -1;
  bool isUsbfs = false;
  int claimedInterface = -1;
  std::string devPath;

  ~AnimeUsbHandle() { closeHandle(); }

  void closeHandle() {
    if (fd >= 0) {
      if (isUsbfs && claimedInterface >= 0) {
        ioctl(fd, USBDEVFS_RELEASEINTERFACE, &claimedInterface);
        claimedInterface = -1;
      }
      close(fd);
      fd = -1;
    }
    isUsbfs = false;
    devPath.clear();
  }

  bool openDevice(std::string &errOut) {
    closeHandle();
    std::error_code ec;

    // 1. Prefer kernel hidraw node for 0x0B05:0x193B (no kernel driver detach needed)
    for (const auto &entry : fs::directory_iterator("/sys/class/hidraw", ec)) {
      uint16_t vid = 0, pid = 0;
      if (!parseHidrawVidPid(entry.path(), vid, pid))
        continue;
      if (vid == NativeAnimeUsb::ASUS_VID && pid == NativeAnimeUsb::ANIME_PID) {
        std::string node = "/dev/" + entry.path().filename().string();
        int hfd = open(node.c_str(), O_RDWR | O_CLOEXEC);
        if (hfd >= 0) {
          fd = hfd;
          isUsbfs = false;
          devPath = node;
          return true;
        }
        errOut = "Cannot open " + node + ": " + std::strerror(errno);
      }
    }

    // 2. Fallback: raw usbfs node /dev/bus/usb/BBB/DDD when usbhid is not bound
    for (const auto &entry :
         fs::directory_iterator("/sys/bus/usb/devices", ec)) {
      std::string vidStr = readSysfsLine(entry.path() / "idVendor");
      std::string pidStr = readSysfsLine(entry.path() / "idProduct");
      if (vidStr != "0b05" || pidStr != "193b")
        continue;

      std::string busStr = readSysfsLine(entry.path() / "busnum");
      std::string devStr = readSysfsLine(entry.path() / "devnum");
      if (busStr.empty() || devStr.empty())
        continue;

      int bus = std::atoi(busStr.c_str());
      int dev = std::atoi(devStr.c_str());
      char node[64];
      std::snprintf(node, sizeof(node), "/dev/bus/usb/%03d/%03d", bus, dev);

      int ufd = open(node, O_RDWR | O_CLOEXEC);
      if (ufd < 0) {
        errOut = std::string("Cannot open ") + node + ": " +
                 std::strerror(errno) +
                 " (check 99-roguex.rules udev permissions)";
        return false;
      }

      // Detach any bound kernel driver cleanly before claiming interface 0
      struct usbdevfs_ioctl dis{};
      dis.ifno = 0;
      dis.ioctl_code = USBDEVFS_DISCONNECT;
      dis.data = nullptr;
      ioctl(ufd, USBDEVFS_IOCTL, &dis);

      int iface = 0;
      if (ioctl(ufd, USBDEVFS_CLAIMINTERFACE, &iface) < 0) {
        errOut = std::string("USB interface 0 busy on ") + node + ": " +
                 std::strerror(errno) +
                 " (stop asusd or let Auto-Hybrid route via asusctl)";
        close(ufd);
        return false;
      }

      fd = ufd;
      isUsbfs = true;
      claimedInterface = iface;
      devPath = node;
      return true;
    }

    if (errOut.empty())
      errOut = "AniMe Matrix USB device (0b05:193b) not found";
    return false;
  }

  bool sendPacket(const std::array<uint8_t, NativeAnimeUsb::PACKET_SIZE> &pkt,
                  std::string &errOut) {
    if (fd < 0) {
      errOut = "AniMe USB handle not open";
      return false;
    }

    if (!isUsbfs) {
      std::array<uint8_t, NativeAnimeUsb::PACKET_SIZE> buf = pkt;
      if (ioctl(fd, HIDIOCSFEATURE(buf.size()), buf.data()) >= 0)
        return true;
      errOut = std::string("HIDIOCSFEATURE failed on ") + devPath + ": " +
               std::strerror(errno);
      return false;
    }

    // HID Class SET_REPORT (Feature = 0x03, Report ID = 0x5E) over usbfs
    std::array<uint8_t, NativeAnimeUsb::PACKET_SIZE> buf = pkt;
    struct usbdevfs_ctrltransfer ctrl{};
    ctrl.bRequestType = 0x21;
    ctrl.bRequest = 0x09;
    ctrl.wValue = static_cast<uint16_t>(0x0300u | NativeAnimeUsb::ANIME_REPORT_ID);
    ctrl.wIndex = 0x0000;
    ctrl.wLength = static_cast<uint16_t>(buf.size());
    ctrl.timeout = 1000;
    ctrl.data = buf.data();

    if (ioctl(fd, USBDEVFS_CONTROL, &ctrl) >= 0)
      return true;
    errOut = std::string("USBDEVFS_CONTROL failed on ") + devPath + ": " +
             std::strerror(errno);
    return false;
  }

  bool wakeUp(std::string &errOut) {
    return sendPacket(NativeAnimeUsb::buildWakeUpPacket(), errOut);
  }
};

std::mutex g_NativeAnimeMutex;
std::atomic<bool> g_NativeAnimeStop{false};
std::atomic<bool> g_NativeAnimeRunning{false};
std::thread g_NativeAnimeThread;

void joinThreadLocked() {
  g_NativeAnimeStop.store(true);
  if (g_NativeAnimeThread.joinable()) {
    g_NativeAnimeThread.join();
  }
  g_NativeAnimeRunning.store(false);
}

bool sendSingleCommand(
    const std::vector<std::array<uint8_t, NativeAnimeUsb::PACKET_SIZE>> &pkts,
    std::string &errOut) {
  std::lock_guard<std::mutex> lock(g_NativeAnimeMutex);
  AnimeUsbHandle h;
  if (!h.openDevice(errOut))
    return false;
  if (!h.wakeUp(errOut))
    return false;
  for (const auto &p : pkts) {
    if (!h.sendPacket(p, errOut))
      return false;
  }
  return true;
}

bool playLinearFrames(std::vector<std::vector<uint8_t>> linearFrames,
                      int frameDelayMs, bool loop, int brightnessLevel,
                      std::string &errOut) {
  if (linearFrames.empty()) {
    errOut = "No AniMe frames to render";
    return false;
  }

  NativeAnimeUsb::stopPlayback();

  AnimeModelSpec spec = NativeAnimeUsb::detectModel();

  if (!loop && linearFrames.size() == 1) {
    std::lock_guard<std::mutex> lock(g_NativeAnimeMutex);
    AnimeUsbHandle h;
    if (!h.openDevice(errOut))
      return false;
    if (!h.wakeUp(errOut))
      return false;
    if (!h.sendPacket(NativeAnimeUsb::buildDisplayStatePacket(true), errOut))
      return false;
    h.sendPacket(NativeAnimeUsb::buildBuiltinsTogglePacket(false), errOut);
    h.sendPacket(NativeAnimeUsb::buildBrightnessPacket(brightnessLevel), errOut);

    auto pkts = NativeAnimeUsb::buildPresentPackets(linearFrames[0], spec);
    for (const auto &p : pkts) {
      if (!h.sendPacket(p, errOut))
        return false;
    }
    return true;
  }

  // Verify device opens cleanly before launching background streaming thread
  {
    std::lock_guard<std::mutex> lock(g_NativeAnimeMutex);
    AnimeUsbHandle probe;
    if (!probe.openDevice(errOut))
      return false;
    if (!probe.wakeUp(errOut))
      return false;
    if (!probe.sendPacket(NativeAnimeUsb::buildDisplayStatePacket(true), errOut))
      return false;
    probe.sendPacket(NativeAnimeUsb::buildBuiltinsTogglePacket(false), errOut);
    probe.sendPacket(NativeAnimeUsb::buildBrightnessPacket(brightnessLevel),
                     errOut);
  }

  std::lock_guard<std::mutex> lock(g_NativeAnimeMutex);
  g_NativeAnimeStop.store(false);
  g_NativeAnimeRunning.store(true);

  int clampedDelay = std::clamp(frameDelayMs, 20, 2000);

  g_NativeAnimeThread = std::thread(
      [frames = std::move(linearFrames), spec, clampedDelay, loop]() {
        std::string threadErr;
        AnimeUsbHandle h;
        if (!h.openDevice(threadErr)) {
          g_NativeAnimeRunning.store(false);
          return;
        }
        h.wakeUp(threadErr);

        size_t idx = 0;
        while (!g_NativeAnimeStop.load()) {
          auto t0 = std::chrono::steady_clock::now();
          auto pkts = NativeAnimeUsb::buildPresentPackets(frames[idx], spec);
          bool ok = true;
          for (const auto &p : pkts) {
            if (g_NativeAnimeStop.load() || !h.sendPacket(p, threadErr)) {
              ok = false;
              break;
            }
          }
          if (!ok)
            break;

          ++idx;
          if (idx >= frames.size()) {
            if (!loop)
              break;
            idx = 0;
          }

          // Interruptible pacing accounting for USB transfer duration
          while (!g_NativeAnimeStop.load()) {
            auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                               std::chrono::steady_clock::now() - t0)
                               .count();
            if (elapsed >= clampedDelay)
              break;
            int step = static_cast<int>(
                std::min<long long>(10, clampedDelay - elapsed));
            std::this_thread::sleep_for(std::chrono::milliseconds(step));
          }
        }
        g_NativeAnimeRunning.store(false);
      });

  return true;
}

} // namespace

// =========================================================================
// NativeAuraHid Implementation
// =========================================================================

std::vector<HidAuraDevice> NativeAuraHid::findAuraDevices() {
  std::vector<HidAuraDevice> found;
  std::error_code ec;
  for (const auto &entry : fs::directory_iterator("/sys/class/hidraw", ec)) {
    uint16_t vid = 0, pid = 0;
    if (!parseHidrawVidPid(entry.path(), vid, pid))
      continue;
    if (vid != ASUS_VID || !isSupportedAuraPid(pid))
      continue;
    if (!descriptorContainsReportId(entry.path(), AURA_REPORT_ID))
      continue;

    found.push_back({"/dev/" + entry.path().filename().string(), pid});
  }
  return found;
}

bool NativeAuraHid::isAvailable() { return !findAuraDevices().empty(); }

std::vector<std::string> NativeAuraHid::getSupportedModes() {
  return {"Static", "Breathe", "Cycle", "Rainbow", "Strobe"};
}

std::array<uint8_t, 64>
NativeAuraHid::buildAuraModePacket(uint8_t modeCode, uint8_t r, uint8_t g,
                                   uint8_t b, uint8_t speedByte, bool mono) {
  std::array<uint8_t, 64> msg{};
  msg[0] = AURA_REPORT_ID;
  msg[1] = 0xB3;
  msg[2] = 0x00; // Zone 0 (all)
  msg[3] = modeCode;
  msg[4] = r;
  msg[5] = mono ? 0x00 : g;
  msg[6] = mono ? 0x00 : b;
  msg[7] = speedByte;
  msg[8] = 0x00; // Direction
  msg[9] = (r == 0 && g == 0 && b == 0)
               ? 0xFF
               : (modeCode == 0x01 ? 0x01 : 0x00);
  msg[10] = r;
  msg[11] = mono ? 0x00 : g;
  msg[12] = mono ? 0x00 : b;
  return msg;
}

std::array<uint8_t, 64> NativeAuraHid::buildAuraSetPacket() {
  std::array<uint8_t, 64> msg{};
  msg[0] = AURA_REPORT_ID;
  msg[1] = 0xB5;
  return msg;
}

std::array<uint8_t, 64> NativeAuraHid::buildAuraApplyPacket() {
  std::array<uint8_t, 64> msg{};
  msg[0] = AURA_REPORT_ID;
  msg[1] = 0xB4;
  return msg;
}

std::array<uint8_t, 64> NativeAuraHid::buildAuraBrightnessPacket(int level) {
  std::array<uint8_t, 64> msg{};
  msg[0] = AURA_REPORT_ID;
  msg[1] = 0xBA;
  msg[2] = 0xC5;
  msg[3] = 0xC4;
  msg[4] = static_cast<uint8_t>(std::clamp(level, 0, 3));
  return msg;
}

bool NativeAuraHid::applyAuraMode(const std::string &modeName,
                                  const std::string &hexColor,
                                  std::string &errOut) {
  auto devices = findAuraDevices();
  if (devices.empty()) {
    errOut = "No ASUS Aura HID device (0x0B05, Report 0x5D) detected";
    return false;
  }

  std::string lower = modeName;
  std::transform(lower.begin(), lower.end(), lower.begin(),
                 [](unsigned char c) { return std::tolower(c); });

  uint8_t modeCode = 0x00; // Static
  if (lower == "breathe")
    modeCode = 0x01;
  else if (lower == "cycle" || lower == "rainbow-cycle")
    modeCode = 0x02;
  else if (lower == "rainbow" || lower == "rainbow-wave")
    modeCode = 0x03;
  else if (lower == "pulse" || lower == "strobe")
    modeCode = 0x0A;

  uint8_t r = 0xFF, g = 0x00, b = 0x00;
  parseHexColor(hexColor, r, g, b);

  auto modePkt = buildAuraModePacket(modeCode, r, g, b, 0xEB, false);
  auto setPkt = buildAuraSetPacket();
  auto applyPkt = buildAuraApplyPacket();

  bool anyOk = false;
  for (const auto &dev : devices) {
    int fd = open(dev.devPath.c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) {
      errOut = "Cannot open " + dev.devPath + ": " + std::strerror(errno) +
               " (install/reload 99-roguex.rules)";
      continue;
    }

    bool ok1 = sendAuraReport(fd, modePkt);
    bool ok2 = sendAuraReport(fd, setPkt);
    bool ok3 = sendAuraReport(fd, applyPkt);
    close(fd);

    if (ok1 && ok2 && ok3) {
      anyOk = true;
    } else {
      errOut = "HID write failed on " + dev.devPath + ": " +
               std::strerror(errno);
    }
  }
  return anyOk;
}

bool NativeAuraHid::setBrightness(int level, std::string &errOut) {
  auto devices = findAuraDevices();
  if (devices.empty()) {
    errOut = "No ASUS Aura HID device found";
    return false;
  }
  auto pkt = buildAuraBrightnessPacket(level);
  bool anyOk = false;
  for (const auto &dev : devices) {
    int fd = open(dev.devPath.c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) {
      errOut = "Cannot open " + dev.devPath + ": " + std::strerror(errno);
      continue;
    }
    bool ok = sendAuraReport(fd, pkt);
    close(fd);
    if (ok)
      anyOk = true;
  }
  return anyOk;
}

// =========================================================================
// NativeAnimeUsb Implementation
// =========================================================================

AnimeModelSpec NativeAnimeUsb::getModelSpec(AnimeModel model) {
  switch (model) {
  case AnimeModel::GA401:
    return {AnimeModel::GA401, "GA401", 33, 55, 1245, 410, 5, 1, 0};
  case AnimeModel::GU604:
    return {AnimeModel::GU604, "GU604", 39, 92, 1711, 630, 9, 0, 3};
  case AnimeModel::STRIX:
    return {AnimeModel::STRIX, "STRIX", 34, 68, 810, 490, 29, 0, 16};
  case AnimeModel::GA402:
  default:
    return {AnimeModel::GA402, "GA402", 34, 61, 1450, 490, 11, 0, 2};
  }
}

AnimeModelSpec NativeAnimeUsb::detectModel() {
  std::string hw = AsusWMI::getHardwareModel();
  if (hw.find("401") != std::string::npos)
    return getModelSpec(AnimeModel::GA401);
  if (hw.find("GU604") != std::string::npos ||
      hw.find("604") != std::string::npos)
    return getModelSpec(AnimeModel::GU604);
  if (hw.find("G635") != std::string::npos ||
      hw.find("G615") != std::string::npos ||
      hw.find("G835") != std::string::npos ||
      hw.find("G815") != std::string::npos)
    return getModelSpec(AnimeModel::STRIX);
  return getModelSpec(AnimeModel::GA402);
}

bool NativeAnimeUsb::isDevicePresent() {
  std::error_code ec;
  for (const auto &entry : fs::directory_iterator("/sys/bus/usb/devices", ec)) {
    if (readSysfsLine(entry.path() / "idVendor") == "0b05" &&
        readSysfsLine(entry.path() / "idProduct") == "193b") {
      return true;
    }
  }
  return false;
}

std::array<uint8_t, NativeAnimeUsb::PACKET_SIZE>
NativeAnimeUsb::buildWakeUpPacket() {
  std::array<uint8_t, PACKET_SIZE> pkt{};
  pkt[0] = ANIME_REPORT_ID;
  static constexpr const char kMagic[] = "ASUS Tech.Inc.";
  std::memcpy(pkt.data() + 1, kMagic, sizeof(kMagic) - 1);
  return pkt;
}

std::array<uint8_t, NativeAnimeUsb::PACKET_SIZE>
NativeAnimeUsb::buildBrightnessPacket(int level) {
  std::array<uint8_t, PACKET_SIZE> pkt{};
  pkt[0] = ANIME_REPORT_ID;
  pkt[1] = 0xC0;
  pkt[2] = 0x04;
  pkt[3] = static_cast<uint8_t>(std::clamp(level, 0, 3));
  return pkt;
}

std::array<uint8_t, NativeAnimeUsb::PACKET_SIZE>
NativeAnimeUsb::buildDisplayStatePacket(bool enable) {
  std::array<uint8_t, PACKET_SIZE> pkt{};
  pkt[0] = ANIME_REPORT_ID;
  pkt[1] = 0xC3;
  pkt[2] = 0x01;
  pkt[3] = enable ? 0x00 : 0x80;
  return pkt;
}

std::array<uint8_t, NativeAnimeUsb::PACKET_SIZE>
NativeAnimeUsb::buildBuiltinsTogglePacket(bool enable) {
  std::array<uint8_t, PACKET_SIZE> pkt{};
  pkt[0] = ANIME_REPORT_ID;
  pkt[1] = 0xC4;
  pkt[2] = 0x01;
  pkt[3] = enable ? 0x00 : 0x80;
  return pkt;
}

std::array<uint8_t, NativeAnimeUsb::PACKET_SIZE>
NativeAnimeUsb::buildBuiltinAnimPacket(uint8_t animByte) {
  std::array<uint8_t, PACKET_SIZE> pkt{};
  pkt[0] = ANIME_REPORT_ID;
  pkt[1] = 0xC5;
  pkt[2] = animByte;
  return pkt;
}

std::vector<std::array<uint8_t, NativeAnimeUsb::PACKET_SIZE>>
NativeAnimeUsb::buildPresentPackets(const std::vector<uint8_t> &ledBuf,
                                    const AnimeModelSpec &spec) {
  std::vector<std::array<uint8_t, PACKET_SIZE>> pkts;
  int total = std::min(static_cast<int>(ledBuf.size()), spec.ledCount);
  int pageLen = std::max(1, std::min(spec.updatePageLength, 630));

  for (int start = 0; start < total; start += pageLen) {
    int end = std::min(total, start + pageLen);
    int len = end - start;
    uint16_t startAddr = static_cast<uint16_t>(start + 1);
    uint16_t chunkLen = static_cast<uint16_t>(len);

    std::array<uint8_t, PACKET_SIZE> pkt{};
    pkt[0] = ANIME_REPORT_ID;
    pkt[1] = 0xC0;
    pkt[2] = 0x02;
    pkt[3] = static_cast<uint8_t>(startAddr & 0xFF);
    pkt[4] = static_cast<uint8_t>((startAddr >> 8) & 0xFF);
    pkt[5] = static_cast<uint8_t>(chunkLen & 0xFF);
    pkt[6] = static_cast<uint8_t>((chunkLen >> 8) & 0xFF);
    std::memcpy(pkt.data() + 7, ledBuf.data() + start, static_cast<size_t>(len));
    pkts.push_back(pkt);
  }

  std::array<uint8_t, PACKET_SIZE> flushPkt{};
  flushPkt[0] = ANIME_REPORT_ID;
  flushPkt[1] = 0xC0;
  flushPkt[2] = 0x03;
  pkts.push_back(flushPkt);
  return pkts;
}

std::vector<uint8_t>
NativeAnimeUsb::mapDiagonal74x36ToLinear(const std::vector<uint8_t> &frame74x36,
                                         const AnimeModelSpec &spec) {
  std::vector<uint8_t> ledBuf(static_cast<size_t>(spec.ledCount), 0);
  if (frame74x36.size() <
      static_cast<size_t>(AnimeTextRenderer::WIDTH * AnimeTextRenderer::HEIGHT)) {
    return ledBuf;
  }

  int rowAddr = spec.ledStart;
  for (int py = 0; py < spec.maxRows; ++py) {
    int fx = animeFirstX(spec, py);
    int w = animeWidth(spec, py);
    for (int px = fx; px < w; ++px) {
      int addr = rowAddr - fx + px;
      if (addr < 0 || addr >= spec.ledCount)
        continue;

      int dx = px + (py + 1) / 2;
      int dy = (spec.maxCols - 1 - px) + py / 2 - spec.dyOffset;
      if (dx >= 0 && dx < AnimeTextRenderer::WIDTH && dy >= 0 &&
          dy < AnimeTextRenderer::HEIGHT) {
        ledBuf[static_cast<size_t>(addr)] =
            frame74x36[static_cast<size_t>(dy * AnimeTextRenderer::WIDTH + dx)];
      }
    }
    rowAddr += animePitch(spec, py);
  }
  return ledBuf;
}

void NativeAnimeUsb::stopPlayback() {
  std::lock_guard<std::mutex> lock(g_NativeAnimeMutex);
  joinThreadLocked();
}

bool NativeAnimeUsb::isPlaybackRunning() { return g_NativeAnimeRunning.load(); }

bool NativeAnimeUsb::setDisplayEnabled(bool enable, std::string &errOut) {
  if (!enable)
    stopPlayback();
  return sendSingleCommand({buildDisplayStatePacket(enable)}, errOut);
}

bool NativeAnimeUsb::setBrightness(int level, std::string &errOut) {
  return sendSingleCommand({buildBrightnessPacket(level)}, errOut);
}

bool NativeAnimeUsb::setBuiltinsEnabled(bool enable, std::string &errOut) {
  return sendSingleCommand({buildBuiltinsTogglePacket(enable)}, errOut);
}

bool NativeAnimeUsb::setBuiltinAnimation(const std::string &awakeAnim,
                                         std::string &errOut) {
  stopPlayback();
  // Bit 0: Running (0=BinaryBannerScroll, 1=RogLogoGlitch)
  uint8_t animByte =
      (awakeAnim == "RogLogoGlitch" || awakeAnim == "RogLogo") ? 0x01 : 0x00;
  return sendSingleCommand({buildDisplayStatePacket(true),
                            buildBuiltinsTogglePacket(true),
                            buildBuiltinAnimPacket(animByte)},
                           errOut);
}

bool NativeAnimeUsb::clearDisplay(std::string &errOut) {
  stopPlayback();
  AnimeModelSpec spec = detectModel();
  std::vector<uint8_t> zeros(static_cast<size_t>(spec.ledCount), 0);
  auto pkts = buildPresentPackets(zeros, spec);
  std::vector<std::array<uint8_t, PACKET_SIZE>> seq;
  seq.push_back(buildBuiltinsTogglePacket(false));
  seq.insert(seq.end(), pkts.begin(), pkts.end());
  return sendSingleCommand(seq, errOut);
}

bool NativeAnimeUsb::playText(const std::string &text, int speedIdx,
                              bool staticMode, bool largeFont,
                              int brightnessLevel, std::string &errOut) {
  AnimeModelSpec spec = detectModel();
  std::vector<std::vector<uint8_t>> linearFrames;

  if (staticMode) {
    auto frame = AnimeTextRenderer::renderStaticFrame(text, largeFont);
    linearFrames.push_back(mapDiagonal74x36ToLinear(frame, spec));
    return playLinearFrames(std::move(linearFrames), 100, false,
                            brightnessLevel, errOut);
  }

  int stepPx = 2;
  int delayMs = 60;
  if (speedIdx == 0) {
    stepPx = 1;
    delayMs = 110;
  } else if (speedIdx == 2) {
    stepPx = 3;
    delayMs = 40;
  }

  auto diagFrames =
      AnimeTextRenderer::renderScrollingFrames(text, largeFont, stepPx);
  linearFrames.reserve(diagFrames.size());
  for (const auto &df : diagFrames) {
    linearFrames.push_back(mapDiagonal74x36ToLinear(df, spec));
  }
  return playLinearFrames(std::move(linearFrames), delayMs, true,
                          brightnessLevel, errOut);
}

bool NativeAnimeUsb::playImageFile(const std::string &path, int brightnessLevel,
                                   std::string &errOut) {
  if (!SystemCmd::hasCommand("convert")) {
    errOut = "ImageMagick 'convert' is required to decode custom image files "
             "in standalone mode";
    return false;
  }

  std::string rawPath = Config::getCacheDir() + "/anime_native_img.gray";
  int code = -1;
  std::string out = SystemCmd::execArgv(
      {"convert", path, "-resize", "74x36^", "-gravity", "center", "-extent",
       "74x36", "-colorspace", "Gray", "-depth", "8", "gray:" + rawPath},
      &code);
  if (code != 0 || !fs::exists(rawPath)) {
    errOut = "Failed to decode image: " + out;
    return false;
  }

  std::ifstream in(rawPath, std::ios::binary);
  std::vector<uint8_t> raw((std::istreambuf_iterator<char>(in)),
                           std::istreambuf_iterator<char>());
  if (raw.size() <
      static_cast<size_t>(AnimeTextRenderer::WIDTH * AnimeTextRenderer::HEIGHT)) {
    errOut = "Decoded image frame size mismatch";
    return false;
  }

  AnimeModelSpec spec = detectModel();
  std::vector<std::vector<uint8_t>> frames;
  frames.push_back(mapDiagonal74x36ToLinear(raw, spec));
  return playLinearFrames(std::move(frames), 100, false, brightnessLevel,
                          errOut);
}

bool NativeAnimeUsb::playGifFile(const std::string &path, int brightnessLevel,
                                 std::string &errOut) {
  if (!SystemCmd::hasCommand("convert")) {
    errOut = "ImageMagick 'convert' is required to decode GIF files in "
             "standalone mode";
    return false;
  }

  std::string rawPath = Config::getCacheDir() + "/anime_native_gif.gray";
  int code = -1;
  std::string out = SystemCmd::execArgv(
      {"convert", path, "-coalesce", "-resize", "74x36!", "-colorspace", "Gray",
       "-depth", "8", "gray:" + rawPath},
      &code);
  if (code != 0 || !fs::exists(rawPath)) {
    errOut = "Failed to decode GIF: " + out;
    return false;
  }

  std::ifstream in(rawPath, std::ios::binary);
  std::vector<uint8_t> raw((std::istreambuf_iterator<char>(in)),
                           std::istreambuf_iterator<char>());
  constexpr size_t kFrameSize =
      static_cast<size_t>(AnimeTextRenderer::WIDTH * AnimeTextRenderer::HEIGHT);
  size_t frameCount = raw.size() / kFrameSize;
  if (frameCount == 0) {
    errOut = "GIF produced zero frames";
    return false;
  }

  AnimeModelSpec spec = detectModel();
  std::vector<std::vector<uint8_t>> linearFrames;
  linearFrames.reserve(frameCount);
  for (size_t i = 0; i < frameCount; ++i) {
    std::vector<uint8_t> slice(raw.begin() + static_cast<ptrdiff_t>(i * kFrameSize),
                               raw.begin() +
                                   static_cast<ptrdiff_t>((i + 1) * kFrameSize));
    linearFrames.push_back(mapDiagonal74x36ToLinear(slice, spec));
  }

  return playLinearFrames(std::move(linearFrames), 60, frameCount > 1,
                          brightnessLevel, errOut);
}
