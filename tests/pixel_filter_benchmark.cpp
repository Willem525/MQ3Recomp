#include "pixel_filter.hpp"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <numeric>
#include <vector>

int main() {
    constexpr int width = 240, height = 160, samples = 500;
    std::vector<std::uint32_t> source(width * height);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            // A tile and sprite-like synthetic image with hard diagonal edges.
            const auto color = ((x / 8 + y / 8) & 1) != 0 || x % 29 < y % 29;
            source[y * width + x] = color ? 0xffefb45au : 0xff291b39u;
        }
    }
    std::vector<std::uint32_t> doubled(width * height * 4);
    std::vector<std::uint32_t> quadrupled(width * height * 16);
    const auto run = [&](int factor) {
        std::vector<double> times;
        times.reserve(samples);
        for (int i = -20; i < samples; ++i) {
            const auto start = std::chrono::steady_clock::now();
            mq3::video::scale2x(source, width, height, doubled);
            if (factor == 4) mq3::video::scale2x(doubled, width * 2, height * 2, quadrupled);
            const auto end = std::chrono::steady_clock::now();
            if (i >= 0) times.push_back(std::chrono::duration<double, std::milli>(end - start).count());
        }
        const auto average = std::accumulate(times.begin(), times.end(), 0.0) / samples;
        std::sort(times.begin(), times.end());
        const auto& output = factor == 4 ? quadrupled : doubled;
        std::uint64_t checksum = 0;
        for (auto pixel : output) checksum += pixel;
        std::cout << factor << "x: average=" << average << " ms p95=" << times[474]
                  << " ms checksum=" << checksum << '\n';
    };
    run(2);
    run(4);
}
