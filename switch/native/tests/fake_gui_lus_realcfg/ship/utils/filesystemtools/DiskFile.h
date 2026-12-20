#pragma once
#include <filesystem>
#include <string>
#include <vector>
#include "ship/utils/StringHelper.h"
namespace fs = std::filesystem;
class DiskFile {
  public:
    static bool Exists(const std::string& path);
    static std::vector<std::string> ReadAllLines(const std::string& path);
};
