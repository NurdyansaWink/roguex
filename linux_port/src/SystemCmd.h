#ifndef SYSTEMCMD_H
#define SYSTEMCMD_H

#include <array>
#include <cstdint>
#include <string>
#include <vector>

struct CmdResult {
  bool ok = false;
  int exitCode = -1;
  std::string output;
};

struct AnimeState {
  bool supported = false;
  bool displayEnabled = false;
  int brightness = 2; // 0=Off, 1=Low, 2=Med, 3=High
  bool builtinsEnabled = false;
  bool offWhenUnplugged = true;
  bool offWhenSuspended = true;
  bool offWhenLidClosed = true;
  std::string awakeAnim;
};

struct DaemonStatus {
  bool asusd = false;
  bool supergfxd = false;
  bool acpid = false;
  bool nativeHwmonFan = false;
  bool nativeAuraHid = false;
  bool nativeAnimeUsb = false;
  std::string gpuBackend; // "supergfxctl", "envycontrol", "prime-select", or ""
};

struct AnimeGalleryItem {
  std::string category;
  std::string name;
  std::string path;
};

class SystemCmd {
public:
  // Safe shell-free process execution via Glib::spawn_sync / spawn_async
  static std::string execArgv(const std::vector<std::string> &argv,
                              int *exitCode = nullptr);
  static bool spawnArgvDetached(const std::vector<std::string> &argv);
  static bool hasCommand(const std::string &binary);

  static void notify(const std::string &title, const std::string &msg);

  // Display / Refresh Rate (xrandr, primary output safe)
  static std::string getPrimaryDisplay();
  static std::vector<int> getAvailableRefreshRates();
  static int getMaxRefreshRate();
  static std::string getRefreshRate();
  static bool setRefreshRate(int hz);

  // Auto-Hybrid Backend Router (asusd when active vs Native Standalone)
  static void setForceStandalone(bool force);
  static bool isForceStandalone();
  static bool useAsusdBackend();
  static std::string getBackendSummary();

  // Platform profile & One-Shot 100% Charge (Auto-Hybrid: asusctl or Native)
  static bool setPlatformProfile(int mode); // 0=Balanced, 1=Turbo, 2=Silent
  static CmdResult toggleOneShotCharge();
  static bool isNativeOneShotActive();
  static bool checkAndCompleteNativeOneShot(const std::string &batStatus,
                                            int batPercent,
                                            int &restoredLimitOut);
  static DaemonStatus getDaemonStatus();

  // AniMe Matrix (via asusctl v6+ & D-Bus introspection)
  static std::vector<AnimeGalleryItem> getAnimeGallery();
  static AnimeState getAnimeState();
  static void stopAnimePlayback();
  static bool isAnimePlaybackRunning();
  static CmdResult setAnimeMatrix(bool enable);
  static CmdResult setAnimeBrightness(int level); // 0=Off, 1=Low, 2=Med, 3=High
  static CmdResult setAnimeOffWhenUnplugged(bool offOnBattery);
  static CmdResult setAnimeBuiltinsEnabled(bool enable);
  static CmdResult clearAnimeDisplay();
  static CmdResult setAnimeBuiltin(const std::string &awakeAnim);
  static CmdResult playAnimeText(const std::string &text, int speedIdx,
                                 bool staticMode, bool largeFont);
  static CmdResult setAnimeImage(const std::string &path);
  static CmdResult setAnimeGif(const std::string &path);

  // Keyboard Aura RGB (via asusctl aura)
  static std::vector<std::string> getSupportedAuraModes();
  static CmdResult setAuraMode(const std::string &mode,
                               const std::string &hexColor);

  // GPU Switcher (supergfxctl / envycontrol / prime-select)
  static std::string getGPUBackendName();
  static std::vector<std::string> getSupportedGPUModes();
  static std::string getCurrentGPUMode();
  static CmdResult setGPUMode(const std::string &mode);

  // Fan Curves (validated asusctl fan-curve syntax)
  static CmdResult applyCustomFanCurve(const std::string &profile,
                                       const std::string &fanTarget,
                                       const std::array<int, 8> &pcts);
  static CmdResult resetFanCurve(const std::string &profile);
  static CmdResult setFanCurveProfile(int preset,
                                      const std::string &profile = "Balanced");

  // Process & System Info (native /proc scan, zero fork overhead)
  static bool checkProcess(const std::string &name);
  static bool checkAnyProcess(const std::vector<std::string> &names);
  static std::string getDistroName();
  static std::string getKernelVersion();

  // System Cleaning Tools & Cache Size Inspection
  static uint64_t getTrashSizeBytes();
  static uint64_t getThumbnailsSizeBytes();
  static std::string formatBytes(uint64_t bytes);
  static CmdResult cleanTrash();
  static CmdResult cleanThumbnails();
  static CmdResult cleanAptCache();

  // Updates (proper SemVer comparison)
  static std::string checkGitHubRelease(const std::string &currentVersion);
};

#endif
