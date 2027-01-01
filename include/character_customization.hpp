#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

namespace mq3::cpu {

// Optional local color profile. Fingerprints are supplied by the user's ROM;
// the project does not contain any game tiles or form-specific signatures.
class CharacterCustomization {
public:
    static constexpr std::uint16_t kUnchanged = 0xFFFFu;
    using SectorPixels = std::array<std::uint16_t, 64>;

    struct Form {
        std::vector<std::uint64_t> tile_hashes;
        std::uint16_t color_mask{};
        std::array<std::uint16_t, 16> colors{};
        std::unordered_map<std::uint64_t, SectorPixels> sector_colors;
    };

    static CharacterCustomization load(const std::filesystem::path& path);
    static std::uint64_t fingerprint_tile(std::span<const std::uint8_t> tile) noexcept;
    std::optional<unsigned> identify(std::span<const std::uint8_t> vram,
                                     std::array<std::uint64_t, 64>* tile_hashes = nullptr) const noexcept;
    bool has_sector_colors(unsigned form) const noexcept;
    std::uint16_t color(unsigned form, std::uint16_t attr2, bool color256,
                        unsigned palette_index, std::uint16_t original) const noexcept;
    std::uint16_t sector_color(unsigned form, std::uint16_t attr2, bool color256,
                               std::uint64_t tile_hash, unsigned pixel,
                               std::uint16_t original) const noexcept;

    std::array<Form, 4> forms;
};

} // namespace mq3::cpu
