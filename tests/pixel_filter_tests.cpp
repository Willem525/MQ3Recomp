#include "pixel_filter.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <stdexcept>

static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    constexpr std::uint32_t dark = 0xff101020u;
    constexpr std::uint32_t light = 0xfff0c040u;
    const std::array<std::uint32_t, 9> corner{
        dark, dark, dark,
        dark, light, light,
        dark, light, light,
    };
    std::array<std::uint32_t, 36> doubled{};
    mq3::video::scale2x(corner, 3, 3, doubled);
    require(doubled[2 * 6 + 2] == dark, "diagonal corner is rounded");
    require(doubled[2 * 6 + 3] == light && doubled[3 * 6 + 2] == light &&
            doubled[3 * 6 + 3] == light, "corner preserves the solid region");
    require(doubled[0] == dark && doubled[5 * 6 + 5] == light,
            "edge pixels remain in their source regions");

    std::array<std::uint32_t, 144> quadrupled{};
    mq3::video::scale2x(doubled, 6, 6, quadrupled);
    require(quadrupled[0] == dark && quadrupled[11 * 12 + 11] == light,
            "4x retains the source corners");
    require(quadrupled[4 * 12 + 4] == dark, "4x retains the rounded diagonal");

    std::array<std::uint32_t, 9> flat{};
    flat.fill(light);
    mq3::video::scale2x(flat, 3, 3, doubled);
    require(std::all_of(doubled.begin(), doubled.end(),
                        [](auto pixel) { return pixel == light; }),
            "flat areas remain pixel exact");
}
