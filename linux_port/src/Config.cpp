#include "Config.h"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace fs = std::filesystem;

std::map<std::string, std::string> Config::m_Data;
std::string Config::m_ConfigPath;

std::string Config::getConfigPath() {
  if (!m_ConfigPath.empty())
    return m_ConfigPath;

  const char *xdg = std::getenv("XDG_CONFIG_HOME");
  fs::path base;
  if (xdg && xdg[0] != '\0') {
    base = fs::path(xdg);
  } else {
    const char *home = std::getenv("HOME");
    base = home ? fs::path(home) / ".config" : fs::path("/tmp");
  }

  m_ConfigPath = (base / "roguex" / "config.ini").string();
  return m_ConfigPath;
}

std::string Config::getCacheDir() {
  const char *xdg = std::getenv("XDG_CACHE_HOME");
  fs::path base;
  if (xdg && xdg[0] != '\0') {
    base = fs::path(xdg);
  } else {
    const char *home = std::getenv("HOME");
    base = home ? fs::path(home) / ".cache" : fs::path("/tmp");
  }

  fs::path dir = base / "roguex";
  std::error_code ec;
  fs::create_directories(dir, ec);
  return dir.string();
}

void Config::ensureParentDir(const std::string &filePath) {
  std::error_code ec;
  fs::path parent = fs::path(filePath).parent_path();
  if (!parent.empty()) {
    fs::create_directories(parent, ec);
  }
}

bool Config::parseFile(const std::string &filePath) {
  std::ifstream file(filePath);
  if (!file.is_open())
    return false;

  std::string line;
  while (std::getline(file, line)) {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    if (line.empty() || line[0] == '#')
      continue;

    size_t pos = line.find('=');
    if (pos != std::string::npos && pos > 0) {
      std::string key = line.substr(0, pos);
      std::string value = line.substr(pos + 1);
      m_Data[key] = value;
    }
  }
  return true;
}

void Config::load() {
  m_Data.clear();
  std::string path = getConfigPath();

  if (parseFile(path))
    return;

  // One-time migration from legacy ~/config.txt or ./config.txt
  const char *home = std::getenv("HOME");
  std::string legacyHome =
      home ? (fs::path(home) / "config.txt").string() : "";
  if ((!legacyHome.empty() && parseFile(legacyHome)) ||
      parseFile("config.txt")) {
    flush();
  }
}

void Config::set(const std::string &key, const std::string &value) {
  m_Data[key] = value;
}

void Config::save(const std::string &key, const std::string &value) {
  m_Data[key] = value;
  flush();
}

void Config::flush() {
  std::string path = getConfigPath();
  ensureParentDir(path);

  // Atomic write via temp file to prevent truncation on crash
  std::string tmpPath = path + ".tmp";
  std::ofstream file(tmpPath, std::ios::trunc);
  if (!file.is_open()) {
    std::cerr << "Config: failed to write " << tmpPath << std::endl;
    return;
  }

  for (const auto &pair : m_Data) {
    file << pair.first << "=" << pair.second << "\n";
  }
  file.flush();
  if (!file.good()) {
    std::cerr << "Config: I/O error writing " << tmpPath << std::endl;
    return;
  }
  file.close();

  std::error_code ec;
  fs::rename(tmpPath, path, ec);
  if (ec) {
    std::cerr << "Config: rename failed: " << ec.message() << std::endl;
  }
}

std::string Config::get(const std::string &key,
                        const std::string &defaultValue) {
  auto it = m_Data.find(key);
  if (it != m_Data.end())
    return it->second;
  return defaultValue;
}

int Config::getInt(const std::string &key, int defaultValue) {
  auto it = m_Data.find(key);
  if (it == m_Data.end() || it->second.empty())
    return defaultValue;
  try {
    return std::stoi(it->second);
  } catch (...) {
    return defaultValue;
  }
}

bool Config::getBool(const std::string &key, bool defaultValue) {
  auto it = m_Data.find(key);
  if (it == m_Data.end() || it->second.empty())
    return defaultValue;
  const std::string &v = it->second;
  if (v == "1" || v == "true" || v == "True" || v == "yes")
    return true;
  if (v == "0" || v == "false" || v == "False" || v == "no")
    return false;
  return defaultValue;
}
