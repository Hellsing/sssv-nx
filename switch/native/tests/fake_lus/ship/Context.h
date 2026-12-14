#pragma once

#include <memory>

#include <libultraship/controller/controldeck/ControlDeck.h>

namespace Ship {

class Context {
  public:
    static Context* GetRawInstance();
    std::shared_ptr<LUS::ControlDeck> GetControlDeck();
};

}  // namespace Ship
