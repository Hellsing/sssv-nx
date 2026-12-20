#pragma once
#include <string>
#include <vector>
class StringHelper {
  public:
    static std::vector<std::string> Split(std::string s, const std::string& delimiter);
    static std::string Sprintf(const char* fmt, ...);
};
