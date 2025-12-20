#ifndef CONFIG_H
#define CONFIG_H

#include <map>
#include <string>

class Config {
public:
  static void load();
  static void save(const std::string &key, const std::string &value);
  static std::string get(const std::string &key,
                         const std::string &defaultValue = "");

private:
  static std::map<std::string, std::string> m_Data;
  static const std::string CONFIG_FILE;
};

#endif
