#ifndef CONFIG_H
#define CONFIG_H

#include <map>
#include <string>

class Config {
public:
  static void load();
  static void save(const std::string &key, const std::string &value);
  static void set(const std::string &key, const std::string &value);
  static void flush();

  static std::string get(const std::string &key,
                         const std::string &defaultValue = "");
  static int getInt(const std::string &key, int defaultValue = 0);
  static bool getBool(const std::string &key, bool defaultValue = false);

  static std::string getConfigPath();
  static std::string getCacheDir();

private:
  static std::map<std::string, std::string> m_Data;
  static std::string m_ConfigPath;

  static void ensureParentDir(const std::string &filePath);
  static bool parseFile(const std::string &filePath);
};

#endif
