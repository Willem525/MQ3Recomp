#include "guest_memory.hpp"

#include <iostream>

int main() {
    mq3::cpu::GuestMemory video;
    constexpr std::uint16_t red = 0x001Fu;
    constexpr std::uint16_t green = 0x03E0u;

    video.write16(0x04000000u, 0x0300u); // BG0 and BG1, mode 0.
    video.write16(0x05000002u, red);
    video.write16(0x05000004u, green);
    video.write16(0x06008000u, 1u); // BG0 map uses tile 1.
    video.write16(0x06008800u, 2u); // BG1 map uses tile 2.
    video.write16(0x06000020u, 0x0001u); // Red at x=0, transparent at x=1.
    video.write16(0x06000040u, 0x0022u); // Green at x=0 and x=1.

    // Independent oracle from the GBA layer rule: the lower priority value wins,
    // with the lower BG number winning a tie. Color index zero is transparent.
    unsigned cases = 0;
    for (unsigned bg0_priority = 0; bg0_priority < 4; ++bg0_priority) {
        for (unsigned bg1_priority = 0; bg1_priority < 4; ++bg1_priority) {
            video.write16(0x04000008u, static_cast<std::uint16_t>(0x1000u | bg0_priority));
            video.write16(0x0400000Au, static_cast<std::uint16_t>(0x1100u | bg1_priority));
            const auto frame = video.render_mode0();
            const auto expected = bg0_priority <= bg1_priority ? red : green;
            if (frame[0] != expected || frame[1] != green) {
                std::cerr << "BG0 priority " << bg0_priority << ", BG1 priority "
                          << bg1_priority << ": x=0 expected " << expected << " got "
                          << frame[0] << ", x=1 expected " << green << " got "
                          << frame[1] << '\n';
                return 1;
            }
            ++cases;
        }
    }

    mq3::cpu::GuestMemory object_window;
    object_window.write16(0x04000000u, 0x9100u); // BG0, OBJ, OBJ window.
    object_window.write16(0x04000008u, 0x1000u);
    object_window.write16(0x0400004Au, 0x0001u); // BG0 outside, backdrop inside.
    object_window.write16(0x05000000u, 0x7C00u);
    object_window.write16(0x05000002u, red);
    object_window.write16(0x06008000u, 1u);
    object_window.write16(0x06000020u, 0x0011u);
    object_window.write16(0x06010020u, 0x0001u); // Window only at x=0.
    object_window.write16(0x07000000u, 0x0800u); // OBJ window mode.
    object_window.write16(0x07000002u, 0u);
    object_window.write16(0x07000004u, 1u);
    const auto window_frame = object_window.render_mode0();
    if (window_frame[0] != 0x7C00u || window_frame[1] != red) {
        std::cerr << "OBJ window: expected backdrop at x=0 and BG0 at x=1, got "
                  << window_frame[0] << " and " << window_frame[1] << '\n';
        return 1;
    }
    ++cases;
    object_window.write16(0x04000000u, 0xB100u); // WIN0 takes precedence over OBJ window.
    object_window.write16(0x04000040u, 0x0001u); // WIN0 covers x=0 only.
    object_window.write16(0x04000044u, 0x0001u); // WIN0 covers y=0 only.
    object_window.write16(0x04000048u, 0x0001u); // BG0 visible inside WIN0.
    if (object_window.render_mode0()[0] != red) {
        std::cerr << "WIN0 should take precedence over the OBJ window\n";
        return 1;
    }
    ++cases;
    std::cout << cases << " synthetic video comparisons passed\n";
}
