#pragma once

#include "guest_memory.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

class VideoCapture {
public:
    static constexpr unsigned width = mq3::cpu::GuestMemory::kScreenWidth;
    static constexpr unsigned height = mq3::cpu::GuestMemory::kScreenHeight;
    using Pixels = std::array<Uint32, width * height>;

    void record(mq3::cpu::GuestMemory& memory, const Pixels& pixels) {
        auto& current = frames_[next_];
        current.ticks = SDL_GetTicks();
        current.pixels = pixels;
        memory.capture_video(current.video);
        current.timing = memory.take_video_timing();
        next_ = (next_ + 1u) % capacity;
        count_ = std::min(count_ + 1u, capacity);
    }

    void save() const {
        if (!count_) return;
        std::error_code error;
        std::filesystem::create_directories("logs", error);
        if (error) {
            std::cerr << "F8 video capture directory: " << error.message() << '\n';
            return;
        }
        SDL_Time now{};
        SDL_GetCurrentTime(&now);
        const auto prefix = "logs/f8_video_" + std::to_string(now) + "_" + std::to_string(at(count_ - 1u).ticks);
        const auto bitmap = prefix + ".bmp";
        const auto dump = prefix + ".bin";
        const bool saved_bitmap = save_bitmap(bitmap);
        const bool saved_dump = save_state(dump);
        std::cout << "F8 video capture: " << std::dec << count_ << " frames; BMP="
                  << (saved_bitmap ? bitmap : "error") << "; state="
                  << (saved_dump ? dump : "error") << std::endl;
    }

private:
    static constexpr unsigned capacity = 120;
    struct Frame {
        Uint64 ticks{};
        Pixels pixels;
        mq3::cpu::GuestMemory::VideoSnapshot video;
        mq3::cpu::GuestMemory::VideoTiming timing;
    };
    std::vector<Frame> frames_{capacity};
    unsigned next_{}, count_{};

    const Frame& at(unsigned index) const {
        return frames_[(next_ + capacity - count_ + index) % capacity];
    }

    bool save_bitmap(const std::string& path) const {
        constexpr unsigned columns = 10;
        constexpr unsigned sheet_width = columns * width;
        const auto sheet_height = (count_ + columns - 1u) / columns * height;
        std::vector<Uint32> sheet(sheet_width * sheet_height, 0xFF000000u);
        for (unsigned i = 0; i < count_; ++i) {
            const unsigned x = i % columns * width, y = i / columns * height;
            const auto& pixels = at(i).pixels;
            for (unsigned row = 0; row < height; ++row)
                std::copy_n(pixels.data() + row * width, width, sheet.data() + (y + row) * sheet_width + x);
        }
        std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> image(
            SDL_CreateSurfaceFrom(sheet_width, sheet_height, SDL_PIXELFORMAT_ARGB8888,
                                  sheet.data(), sheet_width * sizeof(Uint32)), SDL_DestroySurface);
        return image && SDL_SaveBMP(image.get(), path.c_str());
    }

    bool save_state(const std::string& path) const {
        auto* file = SDL_IOFromFile(path.c_str(), "wb");
        if (!file) return false;
        // MQ3VID04, LE frame count, then records in BMP reading order.
        // Per frame: ticks (u64), VCOUNT, KEYINPUT, scroll masks (two u8),
        // I/O 0x00..0xDF, OAM, full palette RAM, full VRAM, then 160 x 8 LE scroll values.
        // Timing suffix: frame cycle (u64), then three write summaries in BG VRAM / OBJ VRAM / OAM order.
        // Each: first and last guest cycle (u64), first and last LCD cycle, count, bytes,
        // start/end offsets, first/last guest PC, last link, last bulk-copy source (u32).
        bool ok = SDL_WriteIO(file, "MQ3VID04", 8) == 8 && SDL_WriteU32LE(file, count_);
        const auto write = [&](const auto& bytes) {
            return SDL_WriteIO(file, bytes.data(), bytes.size()) == bytes.size();
        };
        for (unsigned i = 0; ok && i < count_; ++i) {
            const auto& frame = at(i);
            const auto& s = frame.video;
            ok = SDL_WriteU64LE(file, frame.ticks) && SDL_WriteU16LE(file, s.scanline) &&
                 SDL_WriteU16LE(file, s.keys) &&
                 write(std::array{s.line_scroll_layers, s.hidden_text_layers}) &&
                 write(s.registers) && write(s.attributes) && write(s.palette) && write(s.vram);
            for (const auto& line : s.line_scroll)
                for (auto offset : line)
                    ok = ok && SDL_WriteU16LE(file, offset);
            ok = ok && SDL_WriteU64LE(file, frame.timing.cycle);
            for (const auto& w : frame.timing.writes) {
                ok = ok && SDL_WriteU64LE(file, w.first_cycle) && SDL_WriteU64LE(file, w.last_cycle) &&
                     SDL_WriteU32LE(file, w.first_lcd_cycle) && SDL_WriteU32LE(file, w.last_lcd_cycle) &&
                     SDL_WriteU32LE(file, w.transfers) && SDL_WriteU32LE(file, w.bytes) &&
                     SDL_WriteU32LE(file, w.first_offset) && SDL_WriteU32LE(file, w.end_offset) &&
                     SDL_WriteU32LE(file, w.first_pc) && SDL_WriteU32LE(file, w.last_pc) &&
                     SDL_WriteU32LE(file, w.last_link) && SDL_WriteU32LE(file, w.last_source);
            }
        }
        return SDL_CloseIO(file) && ok;
    }
};
