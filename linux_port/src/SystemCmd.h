#ifndef SYSTEMCMD_H
#define SYSTEMCMD_H

#include <string>
#include <vector>

class SystemCmd {
public:
  static std::string execute(const std::string &cmd);

  // Refresh Rate (xrandr)
  static bool setRefreshRate(int hz);

  static void notify(const std::string &title, const std::string &msg);

  // Anime Matrix (via asusctl)
  static void setAnimeMatrix(bool enable);
  static void setAnimeBrightness(int val);
  static std::string setAnimeImage(const std::string &path);
  static std::string setAnimeGif(const std::string &path);
  static void setAnimeRogLogo();
  static std::string getRefreshRate(); // New: Get active rate

  // GPU
  static std::vector<std::string> getSupportedGPUModes();
  static std::string getCurrentGPUMode();
  static void setGPUMode(const std::string &mode);

  // Fan Curves
  // Fan Curves
  static void setFanCurveProfile(int profile); // 0=Default, 1=Quiet, 2=Cool

  static bool checkProcess(const std::string &name);

  // Updates
  static std::string checkForUpdates(); // git pull
  static std::string checkGitHubRelease(
      const std::string &currentVersion); // Check GitHub for new version
  static bool downloadAndInstallUpdate(
      const std::string &downloadUrl); // Download and install update
};

#endif
