#pragma once
#include <memory>
#include "ControllerStick.h"

namespace Ship {
class Controller {
  public:
    Controller() : left(std::make_shared<ControllerStick>()), right(std::make_shared<ControllerStick>()) {}
    std::shared_ptr<ControllerStick> GetLeftStick() { return left; }
    std::shared_ptr<ControllerStick> GetRightStick() { return right; }
    std::shared_ptr<ControllerStick> left;
    std::shared_ptr<ControllerStick> right;
};
}
