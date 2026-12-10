#include "SystemCmd.h"
#include "AnimeTextRenderer.h"
#include "AsusWMI.h"
#include "Config.h"
#include "NativeAsusUsb.h"
#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <glibmm/miscutils.h>
#include <glibmm/spawn.h>
#include <iostream>
#include <mutex>
#include <regex>
#include <set>
#include <sstream>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

namespace fs = std::filesystem;

namespace {

std::mutex g_AnimePidMutex;
pid_t g_AnimePid = -1;
std::atomic<bool> g_ForceStandalone{false};

bool isSystemdUnitActive(const std::string &unit) {
  int code = -1;
  std::string out = SystemCmd::execArgv({"systemctl", "is-active", unit}, &code);
  return (code == 0 && out == "active");
}

std::string trim(std::string s) {
  while (!s.empty() &&
         std::isspace(static_cast<unsigned char>(s.front())) != 0) {
    s.erase(s.begin());
  }
  while (!s.empty() &&
         std::isspace(static_cast<unsigned char>(s.back())) != 0) {
    s.pop_back();
  }
  return s;
}

bool containsErrorCaseInsensitive(const std::string &s) {
  std::string lower = s;
  std::transform(lower.begin(), lower.end(), lower.begin(),
                 [](unsigned char c) { return std::tolower(c); });
  return lower.find("error") != std::string::npos ||
         lower.find("failed") != std::string::npos ||
         lower.find("missing") != std::string::npos;
}

std::vector<int> parseSemver(const std::string &ver) {
  std::vector<int> parts;
  std::string clean = ver;
  if (!clean.empty() && (clean[0] == 'v' || clean[0] == 'V'))
    clean.erase(clean.begin());

  std::stringstream ss(clean);
  std::string tok;
  while (std::getline(ss, tok, '.')) {
    try {
      parts.push_back(std::stoi(tok));
    } catch (...) {
      parts.push_back(0);
    }
  }
  while (parts.size() < 3)
    parts.push_back(0);
  return parts;
}

bool isNewerVersion(const std::string &latest, const std::string &current) {
  auto a = parseSemver(latest);
  auto b = parseSemver(current);
  for (size_t i = 0; i < 3; ++i) {
    if (a[i] != b[i])
      return a[i] > b[i];
  }
  return false;
}

std::string brightnessToAsusctlArg(int level) {
  switch (std::clamp(level, 0, 3)) {
  case 0:
    return "Off";
  case 1:
    return "Low";
  case 2:
    return "Med";
  default:
    return "High";
  }
}

void reapAnimeLocked() {
  if (g_AnimePid > 0) {
    int status = 0;
    pid_t res = waitpid(g_AnimePid, &status, WNOHANG);
    if (res == g_AnimePid || res < 0) {
      g_AnimePid = -1;
    }
  }
}

CmdResult runAsusctl(const std::vector<std::string> &args) {
  std::vector<std::string> argv = {"asusctl"};
  argv.insert(argv.end(), args.begin(), args.end());

  int exitCode = -1;
  std::string out = SystemCmd::execArgv(argv, &exitCode);
  CmdResult r;
  r.exitCode = exitCode;
  r.output = out;
  r.ok = (exitCode == 0) && !containsErrorCaseInsensitive(out);
  return r;
}

std::string animePidFilePath() {
  return Config::getCacheDir() + "/anime.pid";
}

bool isAsusctlProcess(pid_t pid) {
  if (pid <= 1)
    return false;
  std::ifstream comm("/proc/" + std::to_string(pid) + "/comm");
  std::string name;
  if (comm >> name) {
    return name.rfind("asusctl", 0) == 0;
  }
  return false;
}

bool startManagedAnimeProcess(const std::vector<std::string> &argv,
                              std::string &errOut) {
  SystemCmd::stopAnimePlayback();

  std::lock_guard<std::mutex> lock(g_AnimePidMutex);
  try {
    Glib::Pid childPid = 0;
    Glib::spawn_async("", argv,
                      Glib::SPAWN_SEARCH_PATH | Glib::SPAWN_DO_NOT_REAP_CHILD |
                          Glib::SPAWN_STDOUT_TO_DEV_NULL |
                          Glib::SPAWN_STDERR_TO_DEV_NULL,
                      Glib::SlotSpawnChildSetup(), &childPid);
    g_AnimePid = static_cast<pid_t>(childPid);
    std::ofstream pf(animePidFilePath(), std::ios::trunc);
    if (pf.is_open())
      pf << g_AnimePid << "\n";
    return true;
  } catch (const Glib::Error &e) {
    errOut = e.what();
    return false;
  } catch (const std::exception &e) {
    errOut = e.what();
    return false;
  }
}

bool parsePrimaryModeAndRates(std::string &outDisplay, std::string &outMode,
                              std::string &outActiveRate,
                              std::vector<int> &outRates) {
  int exitCode = -1;
  // Use --current instead of --query to read Xorg cached state without triggering
  // hardware DDC/EDID connector probing (which causes X11 Optimus micro-stutters).
  std::string raw = SystemCmd::execArgv({"xrandr", "--current"}, &exitCode);
  if (exitCode != 0 || raw.empty())
    return false;

  std::istringstream iss(raw);
  std::string line;
  std::string currentOutput;
  std::string primaryOutput;
  std::string firstConnected;

  struct OutputInfo {
    std::string activeMode;
    std::string activeRate;
    std::set<int> rates;
  };
  std::map<std::string, OutputInfo> outputs;

  while (std::getline(iss, line)) {
    if (line.empty())
      continue;
    if (line[0] != ' ' && line[0] != '\t') {
      currentOutput.clear();
      std::istringstream ls(line);
      std::string name, state;
      ls >> name >> state;
      if (state == "connected") {
        currentOutput = name;
        if (firstConnected.empty())
          firstConnected = name;
        if (line.find(" primary ") != std::string::npos)
          primaryOutput = name;
      }
      continue;
    }

    if (currentOutput.empty())
      continue;

    if (line.find('*') != std::string::npos) {
      std::istringstream ls(line);
      std::string mode;
      ls >> mode;
      auto &info = outputs[currentOutput];
      info.activeMode = mode;

      std::string tok;
      while (ls >> tok) {
        bool isActive = (tok.find('*') != std::string::npos);
        std::string num;
        for (char c : tok) {
          if (std::isdigit(static_cast<unsigned char>(c)) || c == '.')
            num += c;
        }
        if (num.empty())
          continue;
        try {
          int rounded = static_cast<int>(std::round(std::stod(num)));
          if (rounded >= 30 && rounded <= 500) {
            info.rates.insert(rounded);
            if (isActive) {
              info.activeRate = std::to_string(rounded) + "Hz";
            }
          }
        } catch (...) {
        }
      }
    }
  }

  std::string chosen = !primaryOutput.empty() ? primaryOutput : firstConnected;
  if (chosen.empty() || outputs.find(chosen) == outputs.end())
    return false;

  const auto &info = outputs[chosen];
  outDisplay = chosen;
  outMode = info.activeMode;
  outActiveRate = info.activeRate;
  outRates.assign(info.rates.begin(), info.rates.end());
  return !outDisplay.empty() && !outMode.empty();
}

} // namespace

std::string SystemCmd::execArgv(const std::vector<std::string> &argv,
                                int *exitCode) {
  if (argv.empty()) {
    if (exitCode)
      *exitCode = -1;
    return "";
  }

  std::string outStr;
  std::string errStr;
  int waitStatus = 0;

  try {
    Glib::spawn_sync("", argv, Glib::SPAWN_SEARCH_PATH,
                     Glib::SlotSpawnChildSetup(), &outStr, &errStr,
                     &waitStatus);
    int code = WIFEXITED(waitStatus) ? WEXITSTATUS(waitStatus) : -1;
    if (exitCode)
      *exitCode = code;

    if (!outStr.empty() && !errStr.empty())
      return trim(outStr + "\n" + errStr);
    return trim(!outStr.empty() ? outStr : errStr);
  } catch (const Glib::Error &e) {
    if (exitCode)
      *exitCode = -1;
    return e.what();
  } catch (const std::exception &e) {
    if (exitCode)
      *exitCode = -1;
    return e.what();
  }
}

bool SystemCmd::spawnArgvDetached(const std::vector<std::string> &argv) {
  if (argv.empty())
    return false;
  try {
    Glib::spawn_async("", argv,
                      Glib::SPAWN_SEARCH_PATH | Glib::SPAWN_STDOUT_TO_DEV_NULL |
                          Glib::SPAWN_STDERR_TO_DEV_NULL);
    return true;
  } catch (...) {
    return false;
  }
}

bool SystemCmd::hasCommand(const std::string &binary) {
  return !Glib::find_program_in_path(binary).empty();
}

void SystemCmd::notify(const std::string &title, const std::string &msg) {
  if (!hasCommand("notify-send"))
    return;
  spawnArgvDetached({"notify-send", "-a", "RogueX", title, msg});
}

// ==========================
// DISPLAY / REFRESH RATE
// ==========================

std::string SystemCmd::getPrimaryDisplay() {
  std::string display, mode, activeRate;
  std::vector<int> rates;
  if (parsePrimaryModeAndRates(display, mode, activeRate, rates))
    return display;
  return "";
}

std::vector<int> SystemCmd::getAvailableRefreshRates() {
  std::string display, mode, activeRate;
  std::vector<int> rates;
  parsePrimaryModeAndRates(display, mode, activeRate, rates);
  return rates;
}

int SystemCmd::getMaxRefreshRate() {
  auto rates = getAvailableRefreshRates();
  if (rates.empty())
    return 120;
  return *std::max_element(rates.begin(), rates.end());
}

std::string SystemCmd::getRefreshRate() {
  std::string display, mode, activeRate;
  std::vector<int> rates;
  if (parsePrimaryModeAndRates(display, mode, activeRate, rates) &&
      !activeRate.empty()) {
    return activeRate;
  }
  return "? Hz";
}

namespace {

// Resolves the exact XRandR Mode XID (e.g. "0x5b") for (output, WxH, targetHz).
// Why: Panels like GA401II (LM140LF-1F01) expose TWO 1920x1080@60.00 modes:
//   0x58 (335.38 MHz, vtotal=2564 synthesized FreeSync stretched-vblank)
//   0x5b (167.69 MHz, vtotal=1282 hardware EDID 60Hz)
// Muffin deduplicates (WxH, rate) and keeps ONLY the last entry (0x5b), while
// `xrandr --mode 1920x1080 --rate 60` picks the first (0x58), causing Muffin
// `is_current_mode_known` failure (`this._monitor is undefined` screen freeze).
// Selecting the lowest-pixel-clock (and last on tie) XID avoids the freeze.
std::string resolveExactModeXid(const std::string &targetOutput,
                                const std::string &targetRes, int targetHz) {
  int exitCode = -1;
  std::string raw = SystemCmd::execArgv({"xrandr", "--verbose"}, &exitCode);
  if (exitCode != 0 || raw.empty())
    return "";

  std::istringstream iss(raw);
  std::string line;
  bool inTargetOutput = false;

  struct Candidate {
    std::string xid;
    double mhz = 1e9;
    int rateRounded = 0;
  };
  Candidate currentCand;
  bool haveModeHeader = false;
  std::vector<Candidate> matches;

  std::regex hdrRe(R"(^\s+(\d+x\d+)\s+\((0x[0-9a-fA-F]+)\)\s+([0-9.]+)MHz)");
  std::regex vclkRe(R"(^\s+v:.*clock\s+([0-9.]+)Hz)");

  while (std::getline(iss, line)) {
    if (!line.empty() && line[0] != ' ' && line[0] != '\t') {
      std::istringstream ls(line);
      std::string outName, state;
      ls >> outName >> state;
      inTargetOutput = (outName == targetOutput && state == "connected");
      haveModeHeader = false;
      continue;
    }
    if (!inTargetOutput)
      continue;

    std::smatch m;
    if (std::regex_search(line, m, hdrRe)) {
      if (m[1].str() == targetRes) {
        currentCand.xid = m[2].str();
        try {
          currentCand.mhz = std::stod(m[3].str());
        } catch (...) {
          currentCand.mhz = 1e9;
        }
        haveModeHeader = true;
      } else {
        haveModeHeader = false;
      }
      continue;
    }

    if (haveModeHeader && std::regex_search(line, m, vclkRe)) {
      try {
        int r = static_cast<int>(std::round(std::stod(m[1].str())));
        if (r == targetHz) {
          currentCand.rateRounded = r;
          matches.push_back(currentCand);
        }
      } catch (...) {
      }
      haveModeHeader = false;
    }
  }

  if (matches.empty())
    return "";

  // Prefer hardware EDID mode with lowest pixel clock MHz; break ties by taking
  // the last duplicate entry (matches Muffin MetaMonitor deduplication order).
  const Candidate *best = &matches.front();
  for (const auto &c : matches) {
    if (c.mhz <= best->mhz + 0.05) {
      best = &c;
    }
  }
  return best->xid;
}

} // namespace

bool SystemCmd::setRefreshRate(int hz) {
  std::string display, mode, activeRate;
  std::vector<int> rates;
  if (!parsePrimaryModeAndRates(display, mode, activeRate, rates))
    return false;

  // Snap to closest supported rate if exact integer differs slightly
  if (!rates.empty() &&
      std::find(rates.begin(), rates.end(), hz) == rates.end()) {
    int closest = rates.front();
    for (int r : rates) {
      if (std::abs(r - hz) < std::abs(closest - hz))
        closest = r;
    }
    hz = closest;
  }

  // Skip no-op xrandr call if target refresh rate is already active
  if (activeRate == std::to_string(hz) + "Hz")
    return true;

  std::string exactXid = resolveExactModeXid(display, mode, hz);
  if (!exactXid.empty()) {
    return spawnArgvDetached({"xrandr", "--output", display, "--mode", exactXid});
  }

  return spawnArgvDetached({"xrandr", "--output", display, "--mode", mode,
                            "--rate", std::to_string(hz)});
}

// ==========================
// AUTO-HYBRID BACKEND ROUTER
// ==========================

void SystemCmd::setForceStandalone(bool force) {
  g_ForceStandalone.store(force);
}

bool SystemCmd::isForceStandalone() {
  return g_ForceStandalone.load() ||
         Config::get("backend_mode", "auto") == "native";
}

bool SystemCmd::useAsusdBackend() {
  if (isForceStandalone())
    return false;

  static std::mutex cacheMu;
  static auto lastCheck = std::chrono::steady_clock::time_point{};
  static bool cachedActive = false;

  std::lock_guard<std::mutex> lock(cacheMu);
  auto now = std::chrono::steady_clock::now();
  if (lastCheck.time_since_epoch().count() == 0 ||
      std::chrono::duration_cast<std::chrono::seconds>(now - lastCheck)
              .count() >= 3) {
    cachedActive = hasCommand("asusctl") && isSystemdUnitActive("asusd");
    lastCheck = now;
  }
  return cachedActive;
}

std::string SystemCmd::getBackendSummary() {
  if (useAsusdBackend())
    return "asusd (Hybrid)";
  if (isForceStandalone())
    return "Native (Forced)";
  return "Native Standalone";
}

// ==========================
// PLATFORM PROFILE & ONE-SHOT
// ==========================

bool SystemCmd::setPlatformProfile(int mode) {
  if (useAsusdBackend()) {
    std::string prof = "Balanced";
    if (mode == 1)
      prof = "Performance";
    else if (mode == 2)
      prof = "Quiet";

    CmdResult r = runAsusctl({"profile", "-P", prof});
    if (r.ok)
      return true;
  }
  return AsusWMI::setPlatformProfileNative(mode);
}

bool SystemCmd::isNativeOneShotActive() {
  return Config::getBool("oneshot_active", false);
}

bool SystemCmd::checkAndCompleteNativeOneShot(const std::string &batStatus,
                                              int batPercent,
                                              int &restoredLimitOut) {
  if (!isNativeOneShotActive())
    return false;
  if (batStatus == "Full" || batPercent >= 100) {
    int restore = std::clamp(Config::getInt("oneshot_restore_limit", 80), 40,
                             100);
    AsusWMI::setChargeLimit(restore);
    Config::set("oneshot_active", "0");
    Config::set("charge_limit", std::to_string(restore));
    Config::flush();
    restoredLimitOut = restore;
    return true;
  }
  return false;
}

CmdResult SystemCmd::toggleOneShotCharge() {
  if (useAsusdBackend()) {
    CmdResult r = runAsusctl({"-o"});
    if (r.ok) {
      r.output = "One-Shot 100% toggled via asusd.";
      return r;
    }
  }

  // Native Standalone One-Shot 100% Charge (zero asusd needed)
  CmdResult r;
  if (isNativeOneShotActive()) {
    int restore =
        std::clamp(Config::getInt("oneshot_restore_limit", 80), 40, 100);
    if (AsusWMI::setChargeLimit(restore)) {
      Config::set("oneshot_active", "0");
      Config::flush();
      r.ok = true;
      r.exitCode = 0;
      r.output = "One-Shot cancelled; charge limit restored to " +
                 std::to_string(restore) + "%.";
    } else {
      r.output = "Failed to restore charge limit to " +
                 std::to_string(restore) + "%.";
    }
    return r;
  }

  int current = AsusWMI::getChargeLimit();
  if (current < 40 || current >= 100)
    current = std::clamp(Config::getInt("charge_limit", 80), 40, 95);

  if (AsusWMI::setChargeLimit(100)) {
    Config::set("oneshot_restore_limit", std::to_string(current));
    Config::set("oneshot_active", "1");
    Config::flush();
    r.ok = true;
    r.exitCode = 0;
    r.output = "One-Shot 100% active (Native). Will restore to " +
               std::to_string(current) + "% when full.";
  } else {
    r.output = "Failed to set charge_control_end_threshold to 100%.";
  }
  return r;
}

DaemonStatus SystemCmd::getDaemonStatus() {
  DaemonStatus st;
  st.asusd = isSystemdUnitActive("asusd");
  st.supergfxd = isSystemdUnitActive("supergfxd");
  st.acpid = isSystemdUnitActive("acpid");
  st.nativeHwmonFan = AsusWMI::hasNativeFanCurve();
  st.nativeAuraHid = NativeAuraHid::isAvailable();
  st.nativeAnimeUsb = NativeAnimeUsb::isDevicePresent();
  st.gpuBackend = getGPUBackendName();
  return st;
}

std::vector<AnimeGalleryItem> SystemCmd::getAnimeGallery() {
  std::vector<AnimeGalleryItem> items;
  std::vector<std::pair<std::string, std::string>> roots = {
      {"ROG", "/usr/share/asusd/anime/asus/rog"},
      {"Gaming", "/usr/share/asusd/anime/asus/gaming"},
      {"Music", "/usr/share/asusd/anime/asus/music"},
      {"Trend", "/usr/share/asusd/anime/asus/trend"},
      {"Festive", "/usr/share/asusd/anime/asus/festive"},
      {"Custom", "/usr/share/asusd/anime/custom"},
      {"Local", "/usr/local/share/roguex/anime"},
  };
  if (const char *home = std::getenv("HOME")) {
    roots.push_back({"User", std::string(home) + "/.local/share/roguex/anime"});
  }

  for (const auto &root : roots) {
    std::error_code ec;
    if (!fs::exists(root.second, ec))
      continue;
    for (const auto &entry : fs::directory_iterator(root.second, ec)) {
      if (!entry.is_regular_file())
        continue;
      std::string ext = entry.path().extension().string();
      std::transform(ext.begin(), ext.end(), ext.begin(),
                     [](unsigned char c) { return std::tolower(c); });
      if (ext == ".gif") {
        items.push_back(
            {root.first, entry.path().stem().string(), entry.path().string()});
      }
    }
  }
  std::sort(items.begin(), items.end(),
            [](const AnimeGalleryItem &a, const AnimeGalleryItem &b) {
              if (a.category != b.category)
                return a.category < b.category;
              return a.name < b.name;
            });
  return items;
}

// ==========================
// ANIME MATRIX (Auto-Hybrid: asusd or Native USB 0x0B05:0x193B)
// ==========================

AnimeState SystemCmd::getAnimeState() {
  AnimeState state;

  if (useAsusdBackend()) {
    int exitCode = -1;
    // Single D-Bus call returning (bub(ssss)bbbu):
    // display_enabled, brightness(0..3), builtins_enabled, (boot,awake,sleep,shutdown),
    // off_when_unplugged, off_when_suspended, off_when_lid_closed, brightness_on_battery
    std::string out = execArgv({"busctl", "call", "xyz.ljones.Asusd",
                                "/xyz/ljones/aura/anime", "xyz.ljones.Anime",
                                "DeviceState"},
                               &exitCode);
    if (exitCode == 0 && !out.empty()) {
      std::regex re(
          R"(bub\(ssss\)bbbu\s+(true|false)\s+(\d+)\s+(true|false)\s+\"[^\"]*\"\s+\"([^\"]*)\"\s+\"[^\"]*\"\s+\"[^\"]*\"\s+(true|false)\s+(true|false)\s+(true|false))");
      std::smatch m;
      if (std::regex_search(out, m, re)) {
        state.supported = true;
        state.displayEnabled = (m[1].str() == "true");
        state.brightness = std::clamp(std::stoi(m[2].str()), 0, 3);
        state.builtinsEnabled = (m[3].str() == "true");
        state.awakeAnim = m[4].str();
        state.offWhenUnplugged = (m[5].str() == "true");
        state.offWhenSuspended = (m[6].str() == "true");
        state.offWhenLidClosed = (m[7].str() == "true");
        return state;
      }
    }
  }

  // Native Standalone detection via USB 0b05:193b
  if (NativeAnimeUsb::isDevicePresent()) {
    state.supported = true;
    state.displayEnabled = Config::getBool("anime_display_enabled", true);
    state.brightness = std::clamp(Config::getInt("anime_brightness", 2), 0, 3);
    state.builtinsEnabled = false;
    state.offWhenUnplugged = Config::getBool("anime_off_battery", false);
    state.offWhenSuspended = true;
    state.offWhenLidClosed = true;
  }
  return state;
}

void SystemCmd::stopAnimePlayback() {
  NativeAnimeUsb::stopPlayback();

  std::lock_guard<std::mutex> lock(g_AnimePidMutex);
  reapAnimeLocked();

  auto terminatePid = [](pid_t pid, bool waitChild) {
    if (pid <= 1)
      return;
    kill(pid, SIGTERM);
    for (int i = 0; i < 15; ++i) {
      if (waitChild) {
        int status = 0;
        pid_t res = waitpid(pid, &status, WNOHANG);
        if (res == pid || res < 0)
          return;
      } else if (kill(pid, 0) != 0) {
        return;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    kill(pid, SIGKILL);
    if (waitChild) {
      int status = 0;
      waitpid(pid, &status, 0);
    }
  };

  if (g_AnimePid > 0) {
    terminatePid(g_AnimePid, true);
    g_AnimePid = -1;
  }

  // Also stop any tracked asusctl playback started by a previous CLI/GUI run
  std::string pidFile = animePidFilePath();
  std::ifstream pf(pidFile);
  pid_t savedPid = -1;
  if (pf >> savedPid) {
    if (isAsusctlProcess(savedPid)) {
      terminatePid(savedPid, false);
    }
  }
  pf.close();
  std::error_code ec;
  fs::remove(pidFile, ec);
}

bool SystemCmd::isAnimePlaybackRunning() {
  if (NativeAnimeUsb::isPlaybackRunning())
    return true;
  std::lock_guard<std::mutex> lock(g_AnimePidMutex);
  reapAnimeLocked();
  return g_AnimePid > 0;
}

CmdResult SystemCmd::setAnimeMatrix(bool enable) {
  Config::save("anime_display_enabled", enable ? "1" : "0");
  if (!enable)
    stopAnimePlayback();
  if (useAsusdBackend())
    return runAsusctl({"anime", "-e", enable ? "true" : "false"});

  std::string err;
  bool ok = NativeAnimeUsb::setDisplayEnabled(enable, err);
  return {ok, ok ? 0 : -1,
          ok ? (enable ? "AniMe Matrix enabled (Native)"
                       : "AniMe Matrix disabled (Native)")
             : err};
}

CmdResult SystemCmd::setAnimeBrightness(int level) {
  level = std::clamp(level, 0, 3);
  Config::save("anime_brightness", std::to_string(level));
  if (useAsusdBackend())
    return runAsusctl({"anime", "-b", brightnessToAsusctlArg(level)});

  std::string err;
  bool ok = NativeAnimeUsb::setBrightness(level, err);
  return {ok, ok ? 0 : -1, ok ? ("Brightness set (Native)") : err};
}

CmdResult SystemCmd::setAnimeOffWhenUnplugged(bool offOnBattery) {
  Config::save("anime_off_battery", offOnBattery ? "1" : "0");
  if (useAsusdBackend())
    return runAsusctl(
        {"anime", "--off-when-unplugged", offOnBattery ? "true" : "false"});

  // Enforced natively on AC/Battery power transitions in MainWindow telemetry loop
  return {true, 0,
          offOnBattery ? "Native battery auto-off enabled"
                       : "Native keep-ON on battery enabled"};
}

CmdResult SystemCmd::setAnimeBuiltinsEnabled(bool enable) {
  if (useAsusdBackend())
    return runAsusctl({"anime", "-E", enable ? "true" : "false"});

  std::string err;
  bool ok = NativeAnimeUsb::setBuiltinsEnabled(enable, err);
  return {ok, ok ? 0 : -1, ok ? "Builtins toggled (Native)" : err};
}

CmdResult SystemCmd::clearAnimeDisplay() {
  stopAnimePlayback();
  if (useAsusdBackend()) {
    runAsusctl({"anime", "-E", "false"});
    return runAsusctl({"anime", "-c"});
  }

  std::string err;
  bool ok = NativeAnimeUsb::clearDisplay(err);
  return {ok, ok ? 0 : -1, ok ? "Display cleared (Native)" : err};
}

CmdResult SystemCmd::setAnimeBuiltin(const std::string &awakeAnim) {
  stopAnimePlayback();
  if (useAsusdBackend()) {
    runAsusctl({"anime", "-e", "true"});
    CmdResult r =
        runAsusctl({"anime", "set-builtins", "-a", awakeAnim, "--set", "true"});
    runAsusctl({"anime", "-E", "true"});
    return r;
  }

  std::string err;
  bool ok = NativeAnimeUsb::setBuiltinAnimation(awakeAnim, err);
  return {ok, ok ? 0 : -1,
          ok ? ("Built-in animation active (Native): " + awakeAnim) : err};
}

CmdResult SystemCmd::playAnimeText(const std::string &text, int speedIdx,
                                   bool staticMode, bool largeFont) {
  CmdResult res;
  std::string trimmed = trim(text);
  if (trimmed.empty()) {
    res.output = "Text cannot be empty";
    return res;
  }

  if (!useAsusdBackend()) {
    stopAnimePlayback();
    int bri = std::clamp(Config::getInt("anime_brightness", 2), 1, 3);
    std::string err;
    bool ok = NativeAnimeUsb::playText(trimmed, speedIdx, staticMode, largeFont,
                                       bri, err);
    res.ok = ok;
    res.exitCode = ok ? 0 : -1;
    res.output = ok ? ((staticMode ? "Static text (Native USB): "
                                   : "Scrolling (Native USB): ") +
                       trimmed)
                    : err;
    return res;
  }

  std::string gifPath = Config::getCacheDir() + "/scroll_text.gif";
  std::string err;
  bool generated = false;

  if (staticMode) {
    generated =
        AnimeTextRenderer::generateStaticGif(trimmed, gifPath, largeFont, err);
  } else {
    // Calibrated against GA401 USB HID Write (~100ms/frame) + ASUS official 3cs timing
    int delayCs = 3;
    int stepPx = 2;
    if (speedIdx == 0) {
      delayCs = 8; // Slow (~5.5 LED/s)
      stepPx = 1;
    } else if (speedIdx == 2) {
      delayCs = 2; // Fast (~25 LED/s)
      stepPx = 3;
    }
    generated = AnimeTextRenderer::generateScrollingGif(
        trimmed, gifPath, delayCs, largeFont, stepPx, err);
  }

  if (!generated) {
    res.output = "GIF generation failed: " + err;
    return res;
  }

  stopAnimePlayback();

  // Sequential preparation prevents race conditions with asusd
  CmdResult en = runAsusctl({"anime", "-e", "true"});
  if (!en.ok) {
    res.output = "Failed to enable AniMe display: " + en.output;
    return res;
  }
  runAsusctl({"anime", "-E", "false"});

  if (staticMode) {
    CmdResult play = runAsusctl({"anime", "pixel-gif", "-p", gifPath, "-l", "1"});
    if (play.ok) {
      res.ok = true;
      res.exitCode = 0;
      res.output = "Static text displayed: " + trimmed;
    } else {
      res.output = "asusctl failed: " + play.output;
    }
    return res;
  }

  // Infinite scrolling playback managed via tracked PID (non-blocking UI)
  std::string spawnErr;
  if (!startManagedAnimeProcess(
          {"asusctl", "anime", "pixel-gif", "-p", gifPath, "-l", "0"},
          spawnErr)) {
    res.output = "Failed to start scrolling playback: " + spawnErr;
    return res;
  }

  res.ok = true;
  res.exitCode = 0;
  res.output = "Scrolling active: " + trimmed;
  return res;
}

CmdResult SystemCmd::setAnimeImage(const std::string &path) {
  CmdResult res;
  if (!fs::exists(path)) {
    res.output = "File not found: " + path;
    return res;
  }

  stopAnimePlayback();

  if (!useAsusdBackend()) {
    int bri = std::clamp(Config::getInt("anime_brightness", 2), 1, 3);
    std::string err;
    bool ok = NativeAnimeUsb::playImageFile(path, bri, err);
    return {ok, ok ? 0 : -1,
            ok ? ("Image displayed (Native): " +
                  fs::path(path).filename().string())
               : err};
  }

  runAsusctl({"anime", "-e", "true"});
  runAsusctl({"anime", "-E", "false"});

  std::string targetPath = path;
  if (hasCommand("convert")) {
    std::string tempPath = Config::getCacheDir() + "/anime_image.png";
    int convCode = -1;
    std::string convOut =
        execArgv({"convert", path, "-resize", "128x128^", "-gravity", "center",
                  "-extent", "128x128", "-colorspace", "Gray", "-depth", "8",
                  tempPath},
                 &convCode);
    if (convCode == 0 && fs::exists(tempPath)) {
      targetPath = tempPath;
    } else if (!convOut.empty()) {
      std::cerr << "ImageMagick convert warning: " << convOut << std::endl;
    }
  }

  return runAsusctl({"anime", "image", "-p", targetPath});
}

CmdResult SystemCmd::setAnimeGif(const std::string &path) {
  CmdResult res;
  if (!fs::exists(path)) {
    res.output = "File not found: " + path;
    return res;
  }

  stopAnimePlayback();

  if (!useAsusdBackend()) {
    int bri = std::clamp(Config::getInt("anime_brightness", 2), 1, 3);
    std::string err;
    bool ok = NativeAnimeUsb::playGifFile(path, bri, err);
    return {ok, ok ? 0 : -1,
            ok ? ("Playing GIF (Native): " + fs::path(path).filename().string())
               : err};
  }

  runAsusctl({"anime", "-e", "true"});
  runAsusctl({"anime", "-E", "false"});

  // Detect diagonal 74x36 pixel-perfect GIFs automatically
  bool isDiagonal74x36 = false;
  if (hasCommand("identify")) {
    int idCode = -1;
    std::string dims = execArgv(
        {"identify", "-format", "%wx%h\n", path}, &idCode);
    if (idCode == 0 && dims.rfind("74x36", 0) == 0)
      isDiagonal74x36 = true;
  }

  std::string subcmd = isDiagonal74x36 ? "pixel-gif" : "gif";
  std::string spawnErr;
  if (!startManagedAnimeProcess(
          {"asusctl", "anime", subcmd, "-p", path, "-l", "0"}, spawnErr)) {
    res.output = "Failed to start GIF playback: " + spawnErr;
    return res;
  }

  res.ok = true;
  res.exitCode = 0;
  res.output = "Playing GIF (" + subcmd + "): " + fs::path(path).filename().string();
  return res;
}

// ==========================
// KEYBOARD AURA RGB (Auto-Hybrid: asusd or Native HIDRAW)
// ==========================

std::vector<std::string> SystemCmd::getSupportedAuraModes() {
  std::vector<std::string> modes;
  if (useAsusdBackend()) {
    int exitCode = -1;
    std::string out = execArgv({"asusctl", "-s"}, &exitCode);
    if (exitCode == 0 && !out.empty()) {
      std::istringstream iss(out);
      std::string line;
      bool inAuraModes = false;
      while (std::getline(iss, line)) {
        if (line.find("Supported Aura Modes:") != std::string::npos) {
          inAuraModes = true;
          continue;
        }
        if (inAuraModes) {
          if (line.find(']') != std::string::npos)
            break;
          std::string t = trim(line);
          if (t == "[" || t.empty())
            continue;
          if (!t.empty() && t.back() == ',')
            t.pop_back();
          if (!t.empty())
            modes.push_back(t);
        }
      }
    }
  }

  if (modes.empty() && NativeAuraHid::isAvailable()) {
    return NativeAuraHid::getSupportedModes();
  }
  return modes;
}

CmdResult SystemCmd::setAuraMode(const std::string &mode,
                                 const std::string &hexColor) {
  std::string lower = mode;
  std::transform(lower.begin(), lower.end(), lower.begin(),
                 [](unsigned char c) { return std::tolower(c); });

  // Validate 6-digit hex color
  std::string color = "ff0000";
  if (hexColor.size() == 6 &&
      std::all_of(hexColor.begin(), hexColor.end(),
                  [](unsigned char c) { return std::isxdigit(c) != 0; })) {
    color = hexColor;
  }

  if (useAsusdBackend()) {
    CmdResult r =
        (lower == "static" || lower == "breathe" || lower == "pulse")
            ? runAsusctl({"aura", lower, "-c", color})
            : runAsusctl({"aura", lower});
    if (r.ok)
      return r;
  }

  std::string err;
  bool ok = NativeAuraHid::applyAuraMode(mode, color, err);
  return {ok, ok ? 0 : -1,
          ok ? ("Aura applied via Native HID (" + mode + " #" + color + ")")
             : err};
}

// ==========================
// GPU SWITCHER (supergfxctl / envycontrol / prime-select)
// ==========================

std::string SystemCmd::getGPUBackendName() {
  if (hasCommand("supergfxctl") && isSystemdUnitActive("supergfxd"))
    return "supergfxctl";
  if (hasCommand("envycontrol"))
    return "envycontrol";
  if (hasCommand("prime-select"))
    return "prime-select";
  return "";
}

std::vector<std::string> SystemCmd::getSupportedGPUModes() {
  std::string backend = getGPUBackendName();
  std::vector<std::string> modes;

  if (backend == "supergfxctl") {
    int exitCode = -1;
    std::string output = execArgv({"supergfxctl", "-s"}, &exitCode);
    if (exitCode == 0) {
      std::string clean;
      for (char c : output) {
        if (c != '[' && c != ']' && c != ' ' && c != '\n' && c != '\r')
          clean += c;
      }
      std::stringstream ss(clean);
      std::string item;
      while (std::getline(ss, item, ',')) {
        if (!item.empty())
          modes.push_back(item);
      }
    }
    return modes;
  }

  if (backend == "envycontrol")
    return {"integrated", "hybrid", "nvidia"};

  if (backend == "prime-select")
    return {"intel", "on-demand", "nvidia"};

  return modes;
}

std::string SystemCmd::getCurrentGPUMode() {
  std::string backend = getGPUBackendName();
  int exitCode = -1;
  if (backend == "supergfxctl") {
    std::string res = execArgv({"supergfxctl", "-g"}, &exitCode);
    return (exitCode == 0) ? res : "";
  }
  if (backend == "envycontrol") {
    std::string res = execArgv({"envycontrol", "--query"}, &exitCode);
    return (exitCode == 0) ? trim(res) : "";
  }
  if (backend == "prime-select") {
    std::string res = execArgv({"prime-select", "query"}, &exitCode);
    return (exitCode == 0) ? trim(res) : "";
  }
  return "";
}

CmdResult SystemCmd::setGPUMode(const std::string &mode) {
  CmdResult r;
  std::string backend = getGPUBackendName();
  int exitCode = -1;

  if (backend == "supergfxctl") {
    r.output = execArgv({"supergfxctl", "-m", mode}, &exitCode);
  } else if (backend == "envycontrol") {
    r.output = execArgv({"pkexec", "envycontrol", "-s", mode}, &exitCode);
  } else if (backend == "prime-select") {
    r.output = execArgv({"pkexec", "prime-select", mode}, &exitCode);
  } else {
    r.output = "No GPU switcher installed (supergfxctl / envycontrol / "
               "prime-select)";
    return r;
  }

  r.exitCode = exitCode;
  r.ok = (exitCode == 0);
  return r;
}

// ==========================
// FAN CURVES (Auto-Hybrid: asusd or Native Kernel hwmon)
// ==========================

CmdResult SystemCmd::applyCustomFanCurve(const std::string &profile,
                                         const std::string &fanTarget,
                                         const std::array<int, 8> &pcts) {
  constexpr std::array<int, 8> kTemps = {30, 40, 50, 60, 70, 80, 90, 100};
  std::array<int, 8> safe = pcts;

  // Enforce monotonic non-decreasing curve and thermal safety floor at >= 90C
  for (size_t i = 0; i < 8; ++i) {
    safe[i] = std::clamp(safe[i], 0, 100);
    if (i > 0 && safe[i] < safe[i - 1])
      safe[i] = safe[i - 1];
  }
  safe[6] = std::max(safe[6], 60); // >= 60% at 90C
  safe[7] = std::max(safe[7], 80); // >= 80% at 100C

  std::ostringstream curve;
  for (size_t i = 0; i < 8; ++i) {
    if (i > 0)
      curve << ",";
    curve << kTemps[i] << "c:" << safe[i] << "%";
  }
  std::string data = curve.str();

  if (useAsusdBackend()) {
    std::vector<std::string> targets;
    if (fanTarget == "both" || fanTarget == "CPU + GPU") {
      targets = {"cpu", "gpu"};
    } else if (fanTarget == "gpu" || fanTarget == "GPU") {
      targets = {"gpu"};
    } else {
      targets = {"cpu"};
    }

    CmdResult last;
    bool allOk = true;
    for (const auto &fan : targets) {
      last = runAsusctl(
          {"fan-curve", "-m", profile, "-f", fan, "-D", data, "-E", "true"});
      if (!last.ok) {
        allOk = false;
        break;
      }
    }
    if (allOk) {
      runAsusctl({"fan-curve", "-m", profile, "-e", "true"});
      last.ok = true;
      last.output = profile + " (" + fanTarget + "): " + data;
      return last;
    }
  }

  // Native Standalone kernel hwmon (asus_custom_fan_curve)
  std::string err;
  bool ok = AsusWMI::applyNativeFanCurve(profile, fanTarget, safe, err);
  CmdResult r;
  r.ok = ok;
  r.exitCode = ok ? 0 : -1;
  r.output = ok ? (profile + " (" + fanTarget + ", Native hwmon): " + data)
                : err;
  return r;
}

CmdResult SystemCmd::resetFanCurve(const std::string &profile) {
  if (useAsusdBackend()) {
    CmdResult r = runAsusctl({"fan-curve", "-m", profile, "-d"});
    if (r.ok)
      return r;
  }

  std::string err;
  bool ok = AsusWMI::resetNativeFanCurve(profile, err);
  return {ok, ok ? 0 : -1,
          ok ? ("Reset " + profile + " fan curve to default (Native hwmon)")
             : err};
}

CmdResult SystemCmd::setFanCurveProfile(int preset,
                                        const std::string &profile) {
  if (preset == 0)
    return resetFanCurve(profile);

  std::array<int, 8> quiet = {0, 0, 10, 25, 45, 65, 80, 100};
  std::array<int, 8> cool = {20, 30, 45, 60, 75, 90, 100, 100};
  return applyCustomFanCurve(profile, "both", (preset == 1) ? quiet : cool);
}

// ==========================
// PROCESS & SYSTEM INFO (Native /proc scan, zero fork overhead)
// ==========================

bool SystemCmd::checkAnyProcess(const std::vector<std::string> &names) {
  if (names.empty())
    return false;

  std::error_code ec;
  for (const auto &entry : fs::directory_iterator("/proc", ec)) {
    std::string fname = entry.path().filename().string();
    if (fname.empty() || !std::isdigit(static_cast<unsigned char>(fname[0])))
      continue;

    std::ifstream comm(entry.path() / "comm");
    if (!comm.is_open())
      continue;
    std::string procName;
    if (!std::getline(comm, procName))
      continue;
    while (!procName.empty() &&
           (procName.back() == '\n' || procName.back() == '\r')) {
      procName.pop_back();
    }

    for (const auto &target : names) {
      if (procName == target)
        return true;
    }
  }
  return false;
}

bool SystemCmd::checkProcess(const std::string &processName) {
  return checkAnyProcess({processName});
}

std::string SystemCmd::getDistroName() {
  std::ifstream f("/etc/os-release");
  std::string line;
  while (std::getline(f, line)) {
    if (line.rfind("PRETTY_NAME=", 0) == 0) {
      std::string val = line.substr(12);
      val.erase(std::remove(val.begin(), val.end(), '"'), val.end());
      return trim(val);
    }
  }
  return "Linux";
}

std::string SystemCmd::getKernelVersion() {
  struct utsname u{};
  if (uname(&u) == 0)
    return u.release;
  return "Unknown";
}

// ==========================
// SYSTEM TOOLS (Native FS / Checked Exit Codes)
// ==========================

static uint64_t computeDirectorySize(const fs::path &dir) {
  uint64_t total = 0;
  std::error_code ec;
  if (!fs::exists(dir, ec))
    return 0;
  for (const auto &entry : fs::recursive_directory_iterator(
           dir, fs::directory_options::skip_permission_denied, ec)) {
    std::error_code szEc;
    if (entry.is_regular_file(szEc))
      total += entry.file_size(szEc);
  }
  return total;
}

uint64_t SystemCmd::getTrashSizeBytes() {
  const char *home = std::getenv("HOME");
  if (!home)
    return 0;
  return computeDirectorySize(fs::path(home) / ".local/share/Trash");
}

uint64_t SystemCmd::getThumbnailsSizeBytes() {
  const char *home = std::getenv("HOME");
  if (!home)
    return 0;
  return computeDirectorySize(fs::path(home) / ".cache/thumbnails");
}

std::string SystemCmd::formatBytes(uint64_t bytes) {
  char buf[32];
  if (bytes >= 1024ULL * 1024ULL * 1024ULL) {
    std::snprintf(buf, sizeof(buf), "%.1f GB",
                  bytes / (1024.0 * 1024.0 * 1024.0));
  } else if (bytes >= 1024ULL * 1024ULL) {
    std::snprintf(buf, sizeof(buf), "%.1f MB", bytes / (1024.0 * 1024.0));
  } else if (bytes >= 1024ULL) {
    std::snprintf(buf, sizeof(buf), "%.0f KB", bytes / 1024.0);
  } else {
    std::snprintf(buf, sizeof(buf), "%llu B",
                  static_cast<unsigned long long>(bytes));
  }
  return std::string(buf);
}

static CmdResult clearDirectoryContents(const fs::path &dir,
                                        const std::string &label) {
  CmdResult r;
  std::error_code ec;
  if (!fs::exists(dir, ec)) {
    r.ok = true;
    r.output = label + " is already empty.";
    return r;
  }

  size_t removed = 0;
  for (const auto &entry : fs::directory_iterator(dir, ec)) {
    std::error_code rmEc;
    removed += fs::remove_all(entry.path(), rmEc);
  }
  r.ok = true;
  r.exitCode = 0;
  r.output = label + " cleared (" + std::to_string(removed) + " items removed).";
  return r;
}

CmdResult SystemCmd::cleanTrash() {
  const char *home = std::getenv("HOME");
  if (!home)
    return {false, -1, "HOME not set"};
  return clearDirectoryContents(fs::path(home) / ".local/share/Trash", "Trash");
}

CmdResult SystemCmd::cleanThumbnails() {
  const char *home = std::getenv("HOME");
  if (!home)
    return {false, -1, "HOME not set"};
  return clearDirectoryContents(fs::path(home) / ".cache/thumbnails",
                                "Thumbnails cache");
}

CmdResult SystemCmd::cleanAptCache() {
  CmdResult r;
  int exitCode = -1;
  std::string out = execArgv({"pkexec", "apt-get", "clean"}, &exitCode);
  r.exitCode = exitCode;
  if (exitCode == 0) {
    r.ok = true;
    r.output = "Apt cache cleared successfully.";
  } else if (exitCode == 126 || exitCode == 127) {
    r.ok = false;
    r.output = "Authentication cancelled by user.";
  } else {
    r.ok = false;
    r.output = "Apt clean failed: " + out;
  }
  return r;
}

// ==========================
// UPDATES (SemVer)
// ==========================

std::string SystemCmd::checkGitHubRelease(const std::string &currentVersion) {
  int exitCode = -1;
  std::string json = execArgv(
      {"curl", "-fsSL", "--max-time", "8",
       "https://api.github.com/repos/NurdyansaWink/roguex/releases/latest"},
      &exitCode);

  if (exitCode != 0 || json.empty()) {
    return "Current version: v" + currentVersion +
           "\nCould not reach GitHub Releases API.\n"
           "Check manually: https://github.com/NurdyansaWink/roguex/releases";
  }

  std::regex tagRe("\"tag_name\"\\s*:\\s*\"([^\"]+)\"");
  std::smatch m;
  if (!std::regex_search(json, m, tagRe)) {
    return "You are running v" + currentVersion +
           " (no tagged GitHub release found).";
  }

  std::string latest = m[1].str();
  if (isNewerVersion(latest, currentVersion)) {
    return "New version available: " + latest + " (Current: v" +
           currentVersion +
           ")\nDownload: https://github.com/NurdyansaWink/roguex/releases";
  }
  return "You have the latest version: v" + currentVersion +
         " (Latest release: " + latest + ")";
}
