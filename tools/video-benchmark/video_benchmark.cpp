#include "guest_memory.hpp"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <numeric>
#include <vector>

void measure(const char* label, std::uint16_t display) {
    mq3::cpu::GuestMemory memory;
    memory.write16(0x04000000u, display);
    memory.write16(0x04000008u, 0x1000u);
    memory.write16(0x0400004Au, 0x0001u);
    memory.write16(0x05000002u, 0x001Fu);
    memory.write16(0x06008000u, 1u);
    memory.write16(0x06000020u, 0x1111u);
    memory.write16(0x06010020u, 0x1111u);
    memory.write16(0x07000000u, 0x0800u);
    memory.write16(0x07000004u, 1u);
    volatile std::uint64_t checksum = 0;
    std::vector<double> samples;
    for (unsigned frame = 0; frame < 276; ++frame) {
        memory.write16(0x04000010u, static_cast<std::uint16_t>(frame & 1u));
        const auto start = std::chrono::steady_clock::now();
        const auto pixels = memory.render_frame();
        const auto end = std::chrono::steady_clock::now();
        checksum = checksum + pixels[0];
        if (frame >= 20)
            samples.push_back(std::chrono::duration<double, std::micro>(end - start).count());
    }
    const double mean = std::accumulate(samples.begin(), samples.end(), 0.0) / samples.size();
    std::sort(samples.begin(), samples.end());
    std::cout << label << " mean_us=" << mean << " p50_us=" << samples[127]
              << " p95_us=" << samples[243] << " max_us=" << samples.back()
              << " checksum=" << checksum << '\n';
}

int main() {
    measure("normal", 0x1100u);
    measure("obj_window", 0x9100u);
}
