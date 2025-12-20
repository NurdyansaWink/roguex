#include "Config.h"
#include <fstream>
#include <iostream>
#include <sstream>

std::map<std::string, std::string> Config::m_Data;
const std::string Config::CONFIG_FILE = "config.txt";

void Config::load() {
  std::ifstream file(CONFIG_FILE);
  if (!file.is_open())
    return;

  std::string line;
  while (std::getline(file, line)) {
    size_t delimiterPos = line.find('=');
    if (delimiterPos != std::string::npos) {
      std::string key = line.substr(0, delimiterPos);
      std::string value = line.substr(delimiterPos + 1);
      m_Data[key] = value;
    }
  }
}

void Config::save(const std::string &key, const std::string &value) {
  m_Data[key] = value;

  std::ofstream file(CONFIG_FILE);
  if (file.is_open()) {
    for (const auto &pair : m_Data) {
      file << pair.first << "=" << pair.second << std::endl;
    }
  }
}

std::string Config::get(const std::string &key,
                        const std::string &defaultValue) {
  if (m_Data.find(key) != m_Data.end()) {
    return m_Data[key];
  }
  return defaultValue;
}
