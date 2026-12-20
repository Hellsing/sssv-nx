#pragma once
#include <memory>
#include "ship/controller/controldevice/controller/Controller.h"

namespace LUS {
class ControlDeck {
  public:
    ControlDeck() {
        for (int i = 0; i < 4; ++i) ports[i] = std::make_shared<Ship::Controller>();
    }
    std::shared_ptr<Ship::Controller> GetControllerByPort(uint8_t port) {
        return port < 4 ? ports[port] : nullptr;
    }
    std::shared_ptr<Ship::Controller> ports[4];
};
}
