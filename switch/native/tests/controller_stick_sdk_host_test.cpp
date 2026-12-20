/*
 * Host test exercising the ACTUAL pinned SDK ControllerStick::Process() and
 * SetDeadzone() implementation (not the application bridge fixture).
 *
 * The production ControllerStick.cpp is compiled unchanged from the pinned SDK
 * checkout; unrelated SDK configuration/mapping symbols needed by linked
 * sections are provided by minimal test doubles below.  Linker
 * --gc-sections drops unreachable mapping/config code.
 */
#include "ship/controller/controldevice/controller/ControllerStick.h"
#include "ship/Context.h"
#include "ship/config/ConsoleVariable.h"
#include "ship/utils/StringHelper.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

namespace {

int g_checks = 0;
int g_failures = 0;
int g_cvar_saves = 0;
int g_cvar_set_calls = 0;
int32_t g_last_cvar_value = -999;
std::string g_last_cvar_name;

void Check(bool condition, const char* what) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        std::printf("FAIL: %s\n", what);
    }
}

class TestAxisMapping final : public Ship::ControllerAxisDirectionMapping {
  public:
    TestAxisMapping(uint8_t port, Ship::StickIndex stick, Ship::Direction direction, float* value)
        : Ship::ControllerInputMapping(Ship::PhysicalDeviceType::SDLGamepad),
          Ship::ControllerAxisDirectionMapping(Ship::PhysicalDeviceType::SDLGamepad, port, stick, direction),
          mValue(value) {
    }
    float GetNormalizedAxisDirectionValue() override { return mValue ? *mValue : 0.0f; }
    std::string GetAxisDirectionMappingId() override { return "test-mapping"; }
    void SaveToConfig() override {}
    void EraseFromConfig() override {}
    std::string GetPhysicalDeviceName() override { return "test"; }
    std::string GetPhysicalInputName() override { return "test"; }

  private:
    float* mValue;
};

struct StickInputs {
    float right = 0.0f;
    float left = 0.0f;
    float up = 0.0f;
    float down = 0.0f;
};

std::shared_ptr<Ship::ControllerStick> MakeStick(StickInputs& in) {
    auto stick = std::make_shared<Ship::ControllerStick>(0, Ship::LEFT_STICK);
    stick->AddAxisDirectionMapping(Ship::RIGHT, std::make_shared<TestAxisMapping>(0, Ship::LEFT_STICK, Ship::RIGHT, &in.right));
    stick->AddAxisDirectionMapping(Ship::LEFT, std::make_shared<TestAxisMapping>(0, Ship::LEFT_STICK, Ship::LEFT, &in.left));
    stick->AddAxisDirectionMapping(Ship::UP, std::make_shared<TestAxisMapping>(0, Ship::LEFT_STICK, Ship::UP, &in.up));
    stick->AddAxisDirectionMapping(Ship::DOWN, std::make_shared<TestAxisMapping>(0, Ship::LEFT_STICK, Ship::DOWN, &in.down));
    return stick;
}

void ProcessStick(Ship::ControllerStick& stick, int8_t& x, int8_t& y) {
    x = 123;
    y = -123;
    stick.Process(x, y);
}

}  // namespace

namespace Ship {

/* Minimal test doubles for symbols retained from ControllerStick.cpp. */
Context* Context::GetRawInstance() {
    return reinterpret_cast<Context*>(1);
}

std::shared_ptr<ConsoleVariable> Context::GetConsoleVariables() const {
    static char storage[sizeof(ConsoleVariable)] = {};
    static std::shared_ptr<ConsoleVariable> instance(
        reinterpret_cast<ConsoleVariable*>(storage),
        [](ConsoleVariable*) {});
    return instance;
}

void ConsoleVariable::SetInteger(const char* name, int32_t value) {
    ++g_cvar_set_calls;
    g_last_cvar_name = name != nullptr ? name : "";
    g_last_cvar_value = value;
}

void ConsoleVariable::Save() {
    ++g_cvar_saves;
}

}  // namespace Ship

std::string StringHelper::Sprintf(const char* format, ...) {
    char buffer[512];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    return std::string(buffer);
}

int main() {
    StickInputs in;
    auto stick = MakeStick(in);
    int8_t x = 0;
    int8_t y = 0;

    /* Zero deadzone: neutral stick must stay neutral with no 0/0 NaN. */
    stick->SetDeadzone(0, true);
    Check(g_cvar_saves == 1 && g_last_cvar_value == 0,
          "SetDeadzone(default save) updates cvar and saves once");
    Check(stick->GetDeadzonePercentage() == 0, "deadzone 0 stored");
    in = StickInputs{};
    ProcessStick(*stick, x, y);
    Check(x == 0 && y == 0, "deadzone 0 neutral stick is neutral (no NaN)");

    /* Zero deadzone cardinal values pass through in the real SDK 0..85 range. */
    in = StickInputs{};
    in.right = 32.0f;
    ProcessStick(*stick, x, y);
    Check(x == 32 && y == 0, "deadzone 0 cardinal 32 -> 32");
    in.right = 85.0f;
    ProcessStick(*stick, x, y);
    Check(x == 85 && y == 0, "deadzone 0 cardinal 85 (MAX_AXIS_RANGE) -> 85");
    in.right = 0.0f;
    in.left = 85.0f;
    ProcessStick(*stick, x, y);
    Check(x == -85 && y == 0, "deadzone 0 negative full deflection symmetric");
    in = StickInputs{};
    in.right = -0.0f;
    in.left = 0.0f;
    in.up = 0.0f;
    in.down = 0.0f;
    ProcessStick(*stick, x, y);
    Check(x == 0 && y == 0, "deadzone 0 zero mapping values neutral");
    in = StickInputs{};
    in.right = 3.0f;
    ProcessStick(*stick, x, y);
    Check(x == 3 && y == 0, "deadzone 0 small nonzero cardinal 3 -> 3");

    /* Real SDK default deadzone is 20% (17/85) after construction. */
    in = StickInputs{};
    auto fresh_default = MakeStick(in);
    Check(fresh_default->GetDeadzonePercentage() == 20,
          "SDK default deadzone percentage is 20");
    x = 0; y = 0;
    in.right = 17.0f;
    ProcessStick(*fresh_default, x, y);
    Check(x == 0 && y == 0, "SDK default deadzone 20% zeros input 17");

    /* Deadzone 25% (non-saving UI-style setter) cardinal values. */
    g_cvar_saves = 0;
    g_cvar_set_calls = 0;
    stick->SetDeadzone(25, false);
    Check(g_cvar_saves == 0, "SetDeadzone(false) does not save to disk");
    Check(g_cvar_set_calls == 1 && g_last_cvar_value == 25,
          "SetDeadzone(false) still updates in-memory SDK cvar once");
    Check(stick->GetDeadzonePercentage() == 25, "deadzone 25 stored");
    const struct { float input; int expected; } dz25[] = {
        { 0.0f, 0 },
        { 21.0f, 0 },
        { 22.0f, 1 },   /* just above 21.25 -> ~1 */
        { 32.0f, 14 },  /* (32-21.25)*85/63.75 = 14.33 -> 14 */
        { 69.0f, 63 },  /* (69-21.25)*85/63.75 = 63.66 -> 63 */
        { 85.0f, 85 },  /* full range preserved */
    };
    for (const auto& tc : dz25) {
        in = StickInputs{};
        in.right = tc.input;
        ProcessStick(*stick, x, y);
        if (x != tc.expected) {
            std::printf("DZ25 input=%g got=%d expected=%d\n", tc.input, (int)x, tc.expected);
        }
        Check(x == tc.expected && y == 0, "deadzone 25 cardinal matches SDK semantics");
        /* Same magnitude on the negative direction must be symmetric. */
        in = StickInputs{};
        in.left = tc.input;
        ProcessStick(*stick, x, y);
        Check(x == -tc.expected && y == 0, "deadzone 25 negative is symmetric");
    }

    /* Deadzone 50%: below/at threshold zero, full range preserved. */
    stick->SetDeadzone(50, false);
    in = StickInputs{};
    in.right = 32.0f;
    ProcessStick(*stick, x, y);
    Check(x == 0 && y == 0, "deadzone 50 zeroes input 32");
    in = StickInputs{};
    in.right = 42.0f;
    ProcessStick(*stick, x, y);
    Check(x == 0 && y == 0, "deadzone 50 zeroes input below 42.5");
    in = StickInputs{};
    in.right = 85.0f;
    ProcessStick(*stick, x, y);
    Check(x == 85 && y == 0, "deadzone 50 preserves full 85 deflection");
    /* 69 -> (69-42.5)*85/(85-42.5) = 53.0 exactly -> 53 */
    in = StickInputs{};
    in.right = 69.0f;
    ProcessStick(*stick, x, y);
    Check(x == 53 && y == 0, "deadzone 50 scales input 69 -> 53");

    /* Full diagonal (MAX_AXIS_RANGE,MAX_AXIS_RANGE) is bounded to (69,69). */
    stick->SetDeadzone(0, false);
    in = StickInputs{};
    in.right = 69.0f;
    in.up = 69.0f;
    ProcessStick(*stick, x, y);
    Check(x >= 68 && x <= 69 && y >= 68 && y <= 69 &&
              x != 0 && y != 0 && x > 0 && y > 0,
          "SDK diagonal full deflection bounded to ~69 octagonal range");
    const int8_t diag_x = x;
    const int8_t diag_y = y;
    in = StickInputs{};
    in.left = 69.0f;
    in.down = 69.0f;
    ProcessStick(*stick, x, y);
    Check(x == -diag_x && y == -diag_y,
          "SDK diagonal symmetry all quadrants");
    in = StickInputs{};
    in.right = 69.0f;
    in.down = 69.0f;
    ProcessStick(*stick, x, y);
    Check(x == diag_x && y == -diag_y, "SDK diagonal mixed signs");

    /* Smooth monotonic response across intermediate inputs at deadzone 25. */
    stick->SetDeadzone(25, false);
    int prev_mag = -1;
    for (int value = 0; value <= 85; value += 5) {
        in = StickInputs{};
        in.left = (float)value;
        ProcessStick(*stick, x, y);
        const int mag = x < 0 ? -(int)x : (int)x;
        Check(mag >= prev_mag, "deadzone 25 response is monotonic");
        prev_mag = mag;
    }

    /* Extreme deadzone clamp and no NaN for 100. */
    stick->SetDeadzone(250, false); /* uint8 250 wraps? parameter is uint8_t */
    in = StickInputs{};
    in.right = 85.0f;
    ProcessStick(*stick, x, y);
    Check(x == 0 && y == 0, "oversized deadzone clamps to 100% -> neutral");
    stick->SetDeadzone(100, false);
    in = StickInputs{};
    in.right = 85.0f;
    in.up = 85.0f;
    ProcessStick(*stick, x, y);
    Check(x == 0 && y == 0, "100% deadzone neutral including diagonal");
    stick->ResetDeadzoneToDefault();
    Check(stick->GetDeadzonePercentage() == 20 && g_cvar_saves >= 1,
          "ResetDeadzoneToDefault restores 20");

    std::printf("RESULT: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
