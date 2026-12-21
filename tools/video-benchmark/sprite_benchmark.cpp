#include "guest_memory.hpp"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <numeric>
#include <vector>

void measure(unsigned objects, unsigned size) {
    mq3::cpu::GuestMemory memory;
    memory.write16(0x04000000u, 0x1040u); // Mode 0, OBJ, 1D mapping.
    memory.write16(0x05000000u, 0x7C00u);
    memory.write16(0x05000202u, 0x03FFu);
    for (unsigned tile = 1; tile <= 64; ++tile)
        for (unsigned halfword = 0; halfword < 16; ++halfword)
            memory.write16(0x06010000u + tile * 32u + halfword * 2u, 0x1111u);
    for (unsigned object = 0; object < 128; ++object)
        memory.write16(0x07000000u + object * 8u, 0x0200u);
    const unsigned dimension = 8u << size;
    const unsigned columns = std::max(1u, 240u / dimension);
    for (unsigned object = 0; object < objects; ++object) {
        const unsigned x = (object % columns) * dimension;
        const unsigned y = ((object / columns) * dimension) % 160u;
        memory.write16(0x07000000u + object * 8u, static_cast<std::uint16_t>(y));
        memory.write16(0x07000002u + object * 8u, static_cast<std::uint16_t>((size << 14u) | x));
        memory.write16(0x07000004u + object * 8u, 1u);
    }
    volatile std::uint64_t checksum = 0;
    std::vector<double> samples;
    for (unsigned frame = 0; frame < 276; ++frame) {
        const auto start = std::chrono::steady_clock::now();
        const auto pixels = memory.render_frame();
        const auto end = std::chrono::steady_clock::now();
        checksum = checksum + pixels[frame % pixels.size()];
        if (frame >= 20)
            samples.push_back(std::chrono::duration<double, std::micro>(end - start).count());
    }
    const double mean = std::accumulate(samples.begin(), samples.end(), 0.0) / samples.size();
    std::sort(samples.begin(), samples.end());
    std::cout << "objects=" << objects << " size=" << dimension << " mean_us=" << mean
              << " p50_us=" << samples[127] << " p95_us=" << samples[243]
              << " max_us=" << samples.back() << " checksum=" << checksum << '\n';
}

int main() {
    measure(0, 0);
    measure(1, 0);
    measure(32, 1);
    measure(128, 0);
    measure(128, 1);
    measure(128, 3);
}
