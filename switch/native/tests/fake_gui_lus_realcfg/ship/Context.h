#pragma once
#include <memory>
#include <string>
#include <spdlog/spdlog.h>
#include "ship/config/Config.h"
#include "ship/config/ConsoleVariable.h"
#include "ship/utils/StringHelper.h"

namespace LUS { class ControlDeck; }
namespace Fast { class Fast3dWindow; }

namespace Ship {
class Context {
  public:
    static Context* GetRawInstance();
    std::shared_ptr<ConsoleVariable> GetConsoleVariables();
    std::shared_ptr<Fast::Fast3dWindow> GetWindow();
    std::shared_ptr<LUS::ControlDeck> GetControlDeck();
    std::shared_ptr<Config> GetConfig();
    static std::string GetPathRelativeToAppDirectory(const std::string& filename,
                                                     const std::string& directory = "");
};
}  // namespace Ship
