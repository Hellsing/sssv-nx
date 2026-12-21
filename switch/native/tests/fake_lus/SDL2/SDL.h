#pragma once
/* Minimal host-test SDL surface for controller_bridge.cpp (raw R3/L3 query). */
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct SDL_GameController SDL_GameController;
typedef struct SDL_Window SDL_Window;
typedef enum {
    SDL_CONTROLLER_BUTTON_INVALID = -1,
    SDL_CONTROLLER_BUTTON_A = 0,
    SDL_CONTROLLER_BUTTON_B = 1,
    SDL_CONTROLLER_BUTTON_X = 2,
    SDL_CONTROLLER_BUTTON_Y = 3,
    SDL_CONTROLLER_BUTTON_BACK = 4,
    SDL_CONTROLLER_BUTTON_GUIDE = 5,
    SDL_CONTROLLER_BUTTON_START = 6,
    SDL_CONTROLLER_BUTTON_LEFTSTICK = 7,
    SDL_CONTROLLER_BUTTON_RIGHTSTICK = 8,
    SDL_CONTROLLER_BUTTON_LEFTSHOULDER = 9,
    SDL_CONTROLLER_BUTTON_RIGHTSHOULDER = 10,
    SDL_CONTROLLER_BUTTON_DPAD_UP = 11
} SDL_GameControllerButton;
void SDL_PumpEvents(void);
uint8_t SDL_GameControllerGetButton(SDL_GameController* gamecontroller, int button);
SDL_Window* SDL_GetKeyboardFocus(void);
#ifdef __cplusplus
}
#endif
