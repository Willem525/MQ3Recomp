#pragma once

#include <SDL3/SDL.h>
#include <iostream>
#include <memory>
#include <vector>

inline int capture_gamepad_button() {
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (!SDL_Init(SDL_INIT_GAMEPAD)) return 1;
    struct Cleanup { ~Cleanup() { SDL_Quit(); } } cleanup;

    using Gamepad = std::unique_ptr<SDL_Gamepad, decltype(&SDL_CloseGamepad)>;
    std::vector<Gamepad> gamepads;
    const auto open = [&](SDL_JoystickID id) {
        for (const auto& pad : gamepads)
            if (SDL_GetGamepadID(pad.get()) == id) return;
        if (auto* pad = SDL_OpenGamepad(id)) gamepads.emplace_back(pad, SDL_CloseGamepad);
    };
    int count{};
    std::unique_ptr<SDL_JoystickID, decltype(&SDL_free)> ids(SDL_GetGamepads(&count), SDL_free);
    for (int i = 0; ids && i < count; ++i) open(ids.get()[i]);

    SDL_PumpEvents();
    SDL_FlushEvent(SDL_EVENT_GAMEPAD_BUTTON_DOWN);
    const auto deadline = SDL_GetTicks() + 8000u;
    for (auto now = SDL_GetTicks(); now < deadline; now = SDL_GetTicks()) {
        SDL_Event event{};
        if (!SDL_WaitEventTimeout(&event, static_cast<int>(deadline - now))) break;
        if (event.type == SDL_EVENT_GAMEPAD_ADDED) open(event.gdevice.which);
        if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.button < SDL_GAMEPAD_BUTTON_COUNT) {
            std::cout << unsigned(event.gbutton.button) << '\n';
            return 0;
        }
    }
    std::cout << "timeout\n";
    return 0;
}
