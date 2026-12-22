#pragma once

#include "guest_memory.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

class EepromFile {
    using Image = mq3::cpu::GuestMemory::EepromImage;
    std::filesystem::path path_;
    std::filesystem::path lock_;
    Image original_;
    static constexpr std::size_t kSmallEeprom = 512u;
    bool small_image_ = false;
#ifdef _WIN32
    HANDLE owner_ = INVALID_HANDLE_VALUE;
#endif

    void release_lock() noexcept {
        std::error_code ignored;
        std::filesystem::remove(lock_ / "save.tmp", ignored);
#ifdef _WIN32
        if (owner_ != INVALID_HANDLE_VALUE) {
            CloseHandle(owner_); // The OS also releases this handle after a crash.
            owner_ = INVALID_HANDLE_VALUE;
        }
#endif
        std::filesystem::remove(lock_, ignored);
    }

public:
    EepromFile(const std::filesystem::path& filename, mq3::cpu::GuestMemory& memory)
        : path_(filename), lock_(path_), original_(memory.eeprom_image()) {
        lock_ += ".lock";
#ifdef _WIN32
        // The directory can survive an abnormal exit. The exclusive OS handle,
        // rather than directory existence, identifies a live save owner.
        if (!std::filesystem::create_directory(lock_) &&
            !std::filesystem::is_directory(lock_))
            throw std::runtime_error("Expected an EEPROM lock directory");
        owner_ = CreateFileW((lock_ / "owner").c_str(), GENERIC_READ | GENERIC_WRITE | DELETE,
                             0, nullptr, OPEN_ALWAYS,
                             FILE_ATTRIBUTE_NORMAL | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
        if (owner_ == INVALID_HANDLE_VALUE)
            throw std::runtime_error("EEPROM save is already in use or its lock could not be acquired");
#else
        if (!std::filesystem::create_directory(lock_))
            throw std::runtime_error("EEPROM save is already in use or has a stale lock");
#endif
        try {
            if (std::filesystem::exists(path_)) {
                if (!std::filesystem::is_regular_file(path_))
                    throw std::runtime_error("Expected a regular EEPROM save file");
                const auto size = std::filesystem::file_size(path_);
                if (size != kSmallEeprom && size != original_.size())
                    throw std::runtime_error("Expected a 512- or 8192-byte EEPROM save");
                small_image_ = size == kSmallEeprom;
                original_.fill(0xFFu);
                std::ifstream input(path_, std::ios::binary);
                if (!input.read(reinterpret_cast<char*>(original_.data()),
                                static_cast<std::streamsize>(size)) ||
                    input.peek() != std::char_traits<char>::eof() || input.bad())
                    throw std::runtime_error("Could not read the complete EEPROM save");
                memory.load_eeprom_image(original_);
            }
        } catch (...) {
            release_lock();
            throw;
        }
    }

    EepromFile(const EepromFile&) = delete;
    EepromFile& operator=(const EepromFile&) = delete;

    ~EepromFile() {
        release_lock();
    }

    bool flush(const mq3::cpu::GuestMemory& memory) {
        const auto& image = memory.eeprom_image();
        if (image == original_) return false;
        const auto temporary = lock_ / "save.tmp";
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        const bool keep_small = small_image_ &&
            std::all_of(image.begin() + kSmallEeprom, image.end(),
                        [](auto byte) { return byte == 0xFFu; });
        const auto size = keep_small ? kSmallEeprom : image.size();
        output.write(reinterpret_cast<const char*>(image.data()),
                     static_cast<std::streamsize>(size));
        output.close();
        if (!output) throw std::runtime_error("Could not write EEPROM save");
        std::filesystem::rename(temporary, path_);
        original_ = image;
        small_image_ = keep_small;
        return true;
    }
};
