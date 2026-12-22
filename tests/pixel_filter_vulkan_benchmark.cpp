#include "pixel_filter.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <numeric>
#include <stdexcept>
#include <vector>

static void checked(bool ok) {
    if (!ok) throw std::runtime_error(SDL_GetError());
}

int main() try {
    checked(SDL_Init(SDL_INIT_VIDEO));
    auto* window = SDL_CreateWindow("Synthetic Vulkan filter benchmark", 720, 480, SDL_WINDOW_HIDDEN);
    if (!window) throw std::runtime_error(SDL_GetError());
    auto* renderer = SDL_CreateRenderer(window, "vulkan");
    if (!renderer) throw std::runtime_error(SDL_GetError());
    checked(SDL_SetRenderVSync(renderer, 0));
    checked(SDL_SetRenderLogicalPresentation(renderer, 240, 160, SDL_LOGICAL_PRESENTATION_LETTERBOX));
    constexpr int width = 240, height = 160, samples = 300;
    std::vector<std::uint32_t> source(width * height);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const auto color = ((x / 8 + y / 8) & 1) != 0 || x % 29 < y % 29;
            source[y * width + x] = color ? 0xffefb45au : 0xff291b39u;
        }
    }
    std::vector<std::uint32_t> doubled(width * height * 4);
    std::vector<std::uint32_t> quadrupled(width * height * 16);
    for (int factor : {1, 2, 4}) {
        auto* texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                                          SDL_TEXTUREACCESS_STREAMING, width * factor, height * factor);
        if (!texture) throw std::runtime_error(SDL_GetError());
        checked(SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST));
        std::vector<double> times;
        times.reserve(samples);
        for (int sample = -20; sample < samples; ++sample) {
            const auto start = std::chrono::steady_clock::now();
            const auto* pixels = source.data();
            if (factor >= 2) {
                mq3::video::scale2x(source, width, height, doubled);
                pixels = doubled.data();
            }
            if (factor == 4) {
                mq3::video::scale2x(doubled, width * 2, height * 2, quadrupled);
                pixels = quadrupled.data();
            }
            checked(SDL_UpdateTexture(texture, nullptr, pixels, width * factor * 4));
            checked(SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255));
            checked(SDL_RenderClear(renderer));
            checked(SDL_RenderTexture(renderer, texture, nullptr, nullptr));
            checked(SDL_RenderPresent(renderer));
            const auto end = std::chrono::steady_clock::now();
            if (sample >= 0) times.push_back(std::chrono::duration<double, std::milli>(end - start).count());
        }
        const auto average = std::accumulate(times.begin(), times.end(), 0.0) / samples;
        std::sort(times.begin(), times.end());
        std::cout << factor << "x: average=" << average << " ms p95=" << times[284] << " ms\n";
        SDL_DestroyTexture(texture);
    }
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
