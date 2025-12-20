#include "SystemCmd.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

std::string SystemCmd::execute(const std::string &cmd) {
  std::array<char, 128> buffer;
  std::string result;
  std::unique_ptr<FILE, decltype(&pclose)> pipe(popen(cmd.c_str(), "r"),
                                                pclose);
  if (!pipe) {
    throw std::runtime_error("popen() failed!");
  }
  while (fgets(buffer.data(), buffer.size(), pipe.get()) != nullptr) {
    result += buffer.data();
  }

  // Trim newline at the end
  if (!result.empty() && result.back() == '\n') {
    result.pop_back();
  }

  return result;
}

std::string SystemCmd::checkForUpdates() {
  try {
    // Run git pull
    return execute("git pull");
  } catch (...) {
    return "Error checking for updates. Is git installed?";
  }
}

void SystemCmd::notify(const std::string &title, const std::string &msg) {
  // Fire and forget notification
  std::thread([title, msg]() {
    std::string cmd = "notify-send \"" + title + "\" \"" + msg + "\"";
    system(cmd.c_str());
  }).detach();
}

void SystemCmd::setAnimeMatrix(bool enable) {
  std::string cmd =
      "asusctl anime -e " + std::string(enable ? "true" : "false");
  std::thread([cmd]() { system(cmd.c_str()); }).detach();
}

void SystemCmd::setAnimeBrightness(int val) {
  // asusctl anime -b <0-3> ? or <0-255>? Usually 0-3 for asusctl simple levels,
  // checks needed Assuming simple mapping for now
  std::string cmd = "asusctl anime -b " + std::to_string(val);
  std::thread([cmd]() { system(cmd.c_str()); }).detach();
}

std::string SystemCmd::setAnimeImage(const std::string &path) {
  // Convert to 8-bit Grayscale compliant PNG using ImageMagick
  std::string tempPath = "/tmp/ghelper_anime_temp.png";
  std::string convertCmd = "convert \"" + path +
                           "\" -resize 128x128^ -gravity center -extent "
                           "128x128 -colorspace Gray -depth 8 \"" +
                           tempPath + "\"";

  execute(convertCmd); // Run conversion

  // Use the converted file
  std::string res = execute("asusctl anime image -p \"" + tempPath + "\" 2>&1");
  return res;
}

std::string SystemCmd::setAnimeGif(const std::string &path) {
  std::string res = execute("asusctl anime gif -p \"" + path + "\" 2>&1");
  return res;
}

void SystemCmd::setAnimeRogLogo() {
  // Set Awake animation to RogLogoGlitch and enable it
  execute("asusctl anime set-builtins -a RogLogoGlitch --set true");
  setAnimeMatrix(true); // Ensure it's on
}

bool SystemCmd::setRefreshRate(int hz) {
  // Run in thread to avoid freezing UI
  std::thread([hz]() {
    // 1. Get default display name
    std::string display;
    try {
      // Helper to just run get output
      std::array<char, 128> buffer;
      std::string result;
      std::unique_ptr<FILE, decltype(&pclose)> pipe(
          popen("xrandr | grep ' connected' | awk '{print $1}' | head -n 1",
                "r"),
          pclose);
      if (pipe) {
        while (fgets(buffer.data(), buffer.size(), pipe.get()) != nullptr) {
          result += buffer.data();
        }
        if (!result.empty() && result.back() == '\n')
          result.pop_back();
        display = result;
      }
    } catch (...) {
    }

    if (display.empty())
      return;

    // 2. Set rate for specific display
    // Note: Avoiding --mode 1920x1080 to keep current resolution
    std::string cmd =
        "xrandr --output " + display + " --rate " + std::to_string(hz);

    try {
      system(cmd.c_str());
    } catch (...) {
    }
  }).detach();

  return true;
}

void SystemCmd::setFanCurveProfile(int profile) {
  // 0 = Default, 1 = Quiet, 2 = Cool
  // Note: We apply to MAIN profile (Balanced/Turbo whatever is active? No,
  // asusctl modifies specific profiles) For simplicity, we apply to ALL
  // profiles or just "Balanced"? asusctl fan-curve -m Balanced -D ...

  std::string curveData;
  if (profile == 0) {
    // Default
    std::thread([]() { system("asusctl fan-curve -d"); }).detach();
    return;
  } else if (profile == 1) {
    // Quiet (Passive low temps)
    curveData =
        "30c:0%,45c:0%,55c:10%,65c:30%,75c:50%,85c:70%,90c:80%,95c:100%";
  } else {
    // Cool (Aggressive)
    curveData =
        "30c:20%,40c:30%,50c:45%,60c:60%,70c:75%,80c:90%,90c:100%,100c:100%";
  }

  // Apply to Balanced and Performance (Turbo)
  // asusctl fan-curve -m <Mode> -D <Data>
  std::string cmd1 = "asusctl fan-curve -m Balanced -D " + curveData;
  std::string cmd2 = "asusctl fan-curve -m Performance -D " + curveData;

  std::thread([cmd1, cmd2]() {
    system(cmd1.c_str());
    // system(cmd2.c_str()); // Optional
  }).detach();
}

bool SystemCmd::checkProcess(const std::string &processName) {
  std::string cmd = "pgrep -x \"" + processName + "\"";
  std::string output = execute(cmd);
  return !output.empty();
}

std::string SystemCmd::getRefreshRate() {
  // xrandr | grep '*' | awk '{print $2}'  -> usually gives "120.00*+"
  // We want to extract the number.
  std::string output = execute("xrandr | grep '*' | awk '{print $2}'");
  if (output.empty())
    return "? Hz";

  // Clean up string (remove * and +)
  std::string rate = "";
  for (char c : output) {
    if (isdigit(c) || c == '.')
      rate += c;
  }

  // Convert to int if possible to look nicer (120.00 -> 120)
  try {
    double d = std::stod(rate);
    return std::to_string((int)std::round(d)) + "Hz";
  } catch (...) {
    return rate + "Hz";
  }
}

// GPU
std::vector<std::string> SystemCmd::getSupportedGPUModes() {
  // Output: [Integrated, Hybrid]
  std::string output = execute("supergfxctl -s");
  std::vector<std::string> modes;

  // Simple parse: remove [ and ], split by comma
  std::string clean = "";
  for (char c : output) {
    if (c != '[' && c != ']' && c != ' ' && c != '\n')
      clean += c;
  }

  std::stringstream ss(clean);
  std::string item;
  while (std::getline(ss, item, ',')) {
    if (!item.empty())
      modes.push_back(item);
  }
  return modes;
}

std::string SystemCmd::getCurrentGPUMode() {
  std::string res = execute("supergfxctl -g");
  // Trim newline
  res.erase(std::remove(res.begin(), res.end(), '\n'), res.end());
  return res;
}

void SystemCmd::setGPUMode(const std::string &mode) {
  execute("supergfxctl -m " + mode);
  notify("GPU Mode",
         "Switching to " + mode + "...\nPlease logout if required.");
}

std::string SystemCmd::checkGitHubRelease(const std::string &currentVersion) {
  // Check GitHub API for latest release
  // Replace with actual repo URL when available
  std::string cmd =
      "curl -s 'https://api.github.com/repos/nurdyansa/roguex/releases/latest' "
      "2>/dev/null | grep -Po '\"tag_name\": *\"\\K[^\"]*' || echo 'unknown'";
  std::string latestVersion = execute(cmd);

  // Clean up version string
  latestVersion.erase(
      std::remove(latestVersion.begin(), latestVersion.end(), '\n'),
      latestVersion.end());
  latestVersion.erase(
      std::remove(latestVersion.begin(), latestVersion.end(), 'v'),
      latestVersion.end());

  if (latestVersion.empty() || latestVersion == "unknown") {
    return "Unable to check for updates. Check internet connection.";
  }

  // Simple version comparison (assumes semver)
  if (latestVersion > currentVersion) {
    return "New version available: v" + latestVersion + " (current: v" +
           currentVersion + ")";
  } else {
    return "You have the latest version: v" + currentVersion;
  }
}

bool SystemCmd::downloadAndInstallUpdate(const std::string &downloadUrl) {
  // Download to temp location
  std::string tempPath = "/tmp/roguex_update";
  std::string cmd = "curl -L -o " + tempPath + " '" + downloadUrl + "' 2>&1";
  std::string result = execute(cmd);

  if (result.find("error") != std::string::npos) {
    notify("RogueX Update", "Download failed: " + result);
    return false;
  }

  // Make executable and move to install location (requires pkexec)
  cmd = "pkexec bash -c 'chmod +x " + tempPath + " && mv " + tempPath +
        " /usr/local/bin/roguex'";
  result = execute(cmd);

  notify("RogueX Update", "Update installed! Please restart RogueX.");
  return true;
}
