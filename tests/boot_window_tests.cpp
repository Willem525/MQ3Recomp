#include "boot_window.hpp"
#include <SDL3/SDL_main.h>
#include <iostream>

namespace {

void require(bool ok, const char* description) {
    if (!ok) throw std::runtime_error(description);
}

void push_key(SDL_WindowID window, SDL_Scancode key, bool down) {
    SDL_Event event{};
    event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    event.key.windowID = window;
    event.key.scancode = key;
    event.key.down = down;
    require(SDL_PushEvent(&event), "could not queue keyboard event");
}

} // namespace

void check_default_inputs() {
    BootWindow window;
    mq3::cpu::GuestMemory memory;
    constexpr auto keyinput = 0x04000130u;
    require(window.update(memory), "initial frame failed");
    int count = 0;
    auto** windows = SDL_GetWindows(&count);
    const auto window_id = windows && count == 1 ? SDL_GetWindowID(windows[0]) : 0u;
    SDL_free(windows);
    require(window_id != 0u, "expected a single SDL window");

    push_key(window_id, SDL_SCANCODE_RIGHT, true);
    require(window.update(memory) && memory.read16(keyinput).value == 0x3EFu, "Right press");
    require(window.update(memory) && memory.read16(keyinput).value == 0x3EFu, "Right held");
    push_key(window_id, SDL_SCANCODE_RIGHT, false);
    require(window.update(memory) && memory.read16(keyinput).value == 0x3FFu, "Right release");

    push_key(window_id, SDL_SCANCODE_Z, true);
    push_key(window_id, SDL_SCANCODE_Z, false);
    require(window.update(memory) && memory.read16(keyinput).value == 0x3FEu, "short A tap");
    require(window.update(memory) && memory.read16(keyinput).value == 0x3FFu, "A tap expires");

    push_key(window_id, SDL_SCANCODE_LEFT, true);
    SDL_Event focus{};
    focus.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    focus.window.windowID = window_id;
    require(SDL_PushEvent(&focus), "could not queue focus loss");
    require(window.update(memory) && memory.read16(keyinput).value == 0x3FFu, "focus clears keys");

    require(memory.write16(0x04000000u, 0x0404u) == mq3::cpu::MemoryError::None, "switch to bitmap mode");
    require(window.update(memory), "bitmap transition keeps the window running");
    require(memory.write16(0x04000000u, 0x0402u) == mq3::cpu::MemoryError::None, "switch to affine mode");
    require(window.update(memory), "affine transition keeps the window running");

    SDL_VirtualJoystickDesc virtual_pad;
    SDL_INIT_INTERFACE(&virtual_pad);
    virtual_pad.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    virtual_pad.nbuttons = 1;
    virtual_pad.button_mask = 1u << SDL_GAMEPAD_BUTTON_SOUTH;
    virtual_pad.naxes = 1;
    virtual_pad.axis_mask = 1u << SDL_GAMEPAD_AXIS_LEFTX;
    for (unsigned connection = 0; connection < 2u; ++connection) {
        const auto id = SDL_AttachVirtualJoystick(&virtual_pad);
        require(id != 0, "attach gamepad while window is running");
        std::unique_ptr<SDL_Joystick, decltype(&SDL_CloseJoystick)> joystick(SDL_OpenJoystick(id), SDL_CloseJoystick);
        require(joystick && window.update(memory), "open newly connected gamepad");
        require(SDL_SetJoystickVirtualButton(joystick.get(), 0, true), "press gamepad A");
        require(SDL_SetJoystickVirtualAxis(joystick.get(), 0, 22000), "move left stick");
        SDL_UpdateJoysticks();
        require(window.update(memory) && memory.read16(keyinput).value == 0x3EEu, "gamepad A and Right");
        require(SDL_DetachVirtualJoystick(id), "disconnect gamepad with buttons held");
        require(window.update(memory) && memory.read16(keyinput).value == 0x3FFu, "disconnect clears gamepad input");
    }

    push_key(window_id, SDL_SCANCODE_ESCAPE, true);
    push_key(window_id, SDL_SCANCODE_RETURN, true);
    require(window.update(memory), "Escape opens pause and Enter resumes");
    push_key(window_id, SDL_SCANCODE_ESCAPE, true);
    push_key(window_id, SDL_SCANCODE_UP, true);
    push_key(window_id, SDL_SCANCODE_RETURN, true);
    push_key(window_id, SDL_SCANCODE_RETURN, true);
    push_key(window_id, SDL_SCANCODE_ESCAPE, true);
    require(window.update(memory), "exit confirmation defaults to cancel and returns to pause");
    push_key(window_id, SDL_SCANCODE_ESCAPE, true);
    push_key(window_id, SDL_SCANCODE_UP, true);
    push_key(window_id, SDL_SCANCODE_UP, true);
    push_key(window_id, SDL_SCANCODE_RETURN, true);
    push_key(window_id, SDL_SCANCODE_RIGHT, true);
    push_key(window_id, SDL_SCANCODE_RETURN, true);
    bool running = true;
    for (int frame = 0; frame < 3 && running; ++frame) running = window.update(memory);
    require(!running && window.restart_requested(), "confirmed menu restart requests a fresh boot");
}

int main(int argc, char** argv) try {
    (void)argc;
    (void)argv;
    for (int scale = 1; scale <= 2; ++scale) {
        const char setting[]{static_cast<char>('0' + scale), '\0'};
        require(SDL_setenv_unsafe("MQ3_WINDOW_MODE", setting, 1) == 0, "set requested scale");
        BootWindow window;
        int count{};
        auto** windows = SDL_GetWindows(&count);
        int width{}, height{};
        const bool got_size = windows && count == 1 && SDL_GetWindowSize(windows[0], &width, &height);
        SDL_free(windows);
        require(got_size && width == 720 * scale && height == 480 * scale, "game window follows the selected scale");
    }
    for (const char* filter : {"2", "4"}) {
        require(SDL_setenv_unsafe("MQ3_ANTIALIASING", filter, 1) == 0, "set antialiasing mode");
        BootWindow window;
        mq3::cpu::GuestMemory memory;
        require(window.update(memory), "filtered frame reaches SDL renderer");
        int count{};
        auto** windows = SDL_GetWindows(&count);
        const auto id = windows && count == 1 ? SDL_GetWindowID(windows[0]) : 0u;
        SDL_free(windows);
        require(id != 0, "filtered window has an SDL id");
        push_key(id, SDL_SCANCODE_ESCAPE, true);
        push_key(id, SDL_SCANCODE_RETURN, true);
        require(window.update(memory), "filtered frame opens and resumes the pause menu");
    }
    require(SDL_setenv_unsafe("MQ3_ANTIALIASING", "", 1) == 0, "restore default filter");
    require(SDL_setenv_unsafe("MQ3_WINDOW_MODE", "fullscreen", 1) == 0, "set fullscreen mode");
    {
        BootWindow window;
        int count{};
        auto** windows = SDL_GetWindows(&count);
        int width{}, height{};
        SDL_Rect display{};
#ifdef _WIN32
        constexpr int inset = 1;
#else
        constexpr int inset = 0;
#endif
        const bool borderless = windows && count == 1 &&
            (SDL_GetWindowFlags(windows[0]) & SDL_WINDOW_BORDERLESS) != 0 &&
            (SDL_GetWindowFlags(windows[0]) & SDL_WINDOW_FULLSCREEN) == 0 &&
            SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(windows[0]), &display) &&
            SDL_GetWindowSize(windows[0], &width, &height) &&
            width == std::max(1, display.w - inset) && height == std::max(1, display.h - inset);
        SDL_free(windows);
        require(borderless, "desktop-sized borderless window avoids SDL fullscreen mode");
    }
    require(SDL_setenv_unsafe("MQ3_WINDOW_MODE", "", 1) == 0, "restore default scale");
    check_default_inputs();
    require(SDL_setenv_unsafe("MQ3_KEY_BINDINGS", "6,27,42,40,79,80,82,81,22,4", 1) == 0, "set remapped keyboard");
    require(SDL_setenv_unsafe("MQ3_PAD_BINDINGS", "-1,0,4,6,14,13,11,12,10,9", 1) == 0, "set remapped gamepad");
    BootWindow window;
    mq3::cpu::GuestMemory memory;
    constexpr auto keyinput = 0x04000130u;
    int count{};
    auto** windows = SDL_GetWindows(&count);
    const auto id = windows && count == 1 ? SDL_GetWindowID(windows[0]) : 0u;
    SDL_free(windows);
    require(id != 0u, "expected remapping test window");
    push_key(id, SDL_SCANCODE_Z, true);
    require(window.update(memory) && memory.read16(keyinput).value == 0x3FFu, "old keyboard binding is inactive");
    push_key(id, SDL_SCANCODE_C, true);
    require(window.update(memory) && memory.read16(keyinput).value == 0x3FEu, "new keyboard binding reaches GBA A");
    push_key(id, SDL_SCANCODE_C, false);
    require(window.update(memory) && memory.read16(keyinput).value == 0x3FFu, "remapped keyboard releases");

    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.nbuttons = 1;
    desc.button_mask = 1u << SDL_GAMEPAD_BUTTON_SOUTH;
    const auto pad = SDL_AttachVirtualJoystick(&desc);
    require(pad != 0, "attach virtual remapped controller");
    std::unique_ptr<SDL_Joystick, decltype(&SDL_CloseJoystick)> joystick(SDL_OpenJoystick(pad), SDL_CloseJoystick);
    require(joystick && window.update(memory), "open remapped controller");
    require(SDL_SetJoystickVirtualButton(joystick.get(), 0, true), "press remapped controller button");
    SDL_UpdateJoysticks();
    require(window.update(memory) && memory.read16(keyinput).value == 0x3FDu, "south button reaches GBA B only");
    require(SDL_DetachVirtualJoystick(pad), "detach remapped controller");
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
