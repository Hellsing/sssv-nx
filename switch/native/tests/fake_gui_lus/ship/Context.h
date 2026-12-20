#pragma once
#include <memory>
#include "ship/config/Config.h"
#include "ship/config/ConsoleVariable.h"
#include "fast/Fast3dWindow.h"

namespace LUS {
class ControlDeck;
}

namespace Ship {
class Window;
class Context {
  public:
    static Context* GetRawInstance();
    std::shared_ptr<ConsoleVariable> GetConsoleVariables();
    std::shared_ptr<Fast::Fast3dWindow> GetWindow();
    std::shared_ptr<LUS::ControlDeck> GetControlDeck();
    std::shared_ptr<Config> GetConfig();
};
}
