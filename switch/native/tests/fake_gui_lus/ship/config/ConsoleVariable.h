#pragma once
#include <stdint.h>
#include <string>
#include <unordered_map>

namespace Ship {
class ConsoleVariable {
  public:
    int32_t GetInteger(const char* name, int32_t defaultValue);
    void SetInteger(const char* name, int32_t value);
    void RegisterInteger(const char* name, int32_t defaultValue);
    void Save();
    std::unordered_map<std::string, int32_t> values;
    int save_calls = 0;
};
}
