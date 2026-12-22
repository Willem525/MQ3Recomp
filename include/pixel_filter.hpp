#pragma once

#include <cstdint>
#include <span>

namespace mq3::video {

// Scale2x keeps flat regions unchanged and rounds diagonal stair steps using
// neighbouring source pixels. The caller owns both buffers and their sizes.
inline void scale2x(std::span<const std::uint32_t> source, int width, int height,
                    std::span<std::uint32_t> output) {
    for (int y = 0; y < height; ++y) {
        const int above = (y > 0 ? y - 1 : y) * width;
        const int here = y * width;
        const int below = (y + 1 < height ? y + 1 : y) * width;
        for (int x = 0; x < width; ++x) {
            const int left = x > 0 ? x - 1 : x;
            const int right = x + 1 < width ? x + 1 : x;
            const auto pixel = source[here + x];
            const auto up = source[above + x];
            const auto down = source[below + x];
            const auto west = source[here + left];
            const auto east = source[here + right];
            const int target = (2 * y) * (2 * width) + 2 * x;
            if (up != down && west != east) {
                output[target] = west == up ? west : pixel;
                output[target + 1] = up == east ? east : pixel;
                output[target + 2 * width] = west == down ? west : pixel;
                output[target + 2 * width + 1] = down == east ? east : pixel;
            } else {
                output[target] = output[target + 1] =
                    output[target + 2 * width] = output[target + 2 * width + 1] = pixel;
            }
        }
    }
}

} // namespace mq3::video
