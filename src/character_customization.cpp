#include "character_customization.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <stdexcept>
#include <string_view>

namespace mq3::cpu {
namespace {

constexpr std::string_view kMagicPalette = "MQ3MCL01";
constexpr std::string_view kMagicSector = "MQ3MCL02";
constexpr std::string_view kRomHash = "28ce9d2e800b54c0f6a580e2193c23f80b6e2567890bb9048901a3ff8f163d6c";
constexpr unsigned kTileCount = 64;
constexpr unsigned kTileBytes = 32;

std::uint8_t read_byte(std::istream& input) {
    const auto value = input.get();
    if (value == std::char_traits<char>::eof()) throw std::runtime_error("Truncated character profile");
    return static_cast<std::uint8_t>(value);
}

std::uint16_t read16(std::istream& input) {
    const auto low = read_byte(input);
    return static_cast<std::uint16_t>(low | (unsigned(read_byte(input)) << 8));
}

std::uint64_t read64(std::istream& input) {
    std::uint64_t value{};
    for (unsigned i = 0; i < 8; ++i) value |= std::uint64_t(read_byte(input)) << (8 * i);
    return value;
}

unsigned hex_nibble(char digit) {
    if (digit >= '0' && digit <= '9') return unsigned(digit - '0');
    return unsigned(digit - 'a' + 10);
}

} // namespace

std::uint64_t CharacterCustomization::fingerprint_tile(std::span<const std::uint8_t> tile) noexcept {
    std::uint64_t value = 0xCBF29CE484222325ull;
    for (auto byte : tile) value = (value ^ byte) * 0x100000001B3ull;
    return value;
}

CharacterCustomization CharacterCustomization::load(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot open character profile");
    std::array<char, 8> magic{};
    for (auto& byte : magic) byte = static_cast<char>(read_byte(input));
    const std::string_view format(magic.data(), magic.size());
    const bool sectors = format == kMagicSector;
    if (!sectors && format != kMagicPalette)
        throw std::runtime_error("Invalid character profile format");
    for (unsigned i = 0; i < 32; ++i) {
        const auto expected = (hex_nibble(kRomHash[i * 2]) << 4) | hex_nibble(kRomHash[i * 2 + 1]);
        if (read_byte(input) != expected) throw std::runtime_error("Character profile ROM mismatch");
    }
    CharacterCustomization profile;
    for (auto& form : profile.forms) {
        const auto count = read16(input);
        if (count > 2048) throw std::runtime_error("Character profile has too many tile fingerprints");
        form.tile_hashes.reserve(count);
        for (unsigned i = 0; i < count; ++i) form.tile_hashes.push_back(read64(input));
        if (!std::is_sorted(form.tile_hashes.begin(), form.tile_hashes.end()) ||
            std::adjacent_find(form.tile_hashes.begin(), form.tile_hashes.end()) != form.tile_hashes.end())
            throw std::runtime_error("Unsorted character profile fingerprints");
        form.color_mask = read16(input);
        if (form.color_mask & 1u) throw std::runtime_error("Transparent OBJ color cannot be replaced");
        for (auto& color : form.colors) {
            color = read16(input);
            if (color & 0x8000u) throw std::runtime_error("Invalid GBA character color");
        }
        if (sectors) {
            const auto rule_count = read16(input);
            if (rule_count > 16384u) throw std::runtime_error("Too many character sector rules");
            std::uint64_t previous_hash{};
            for (unsigned rule = 0; rule < rule_count; ++rule) {
                const auto hash = read64(input);
                const auto mask = read64(input);
                const auto replacement = read16(input);
                if (!mask || (replacement & 0x8000u) || (rule && hash < previous_hash))
                    throw std::runtime_error("Invalid character sector rule");
                previous_hash = hash;
                auto [entry, added] = form.sector_colors.try_emplace(hash);
                if (added) entry->second.fill(kUnchanged);
                for (unsigned pixel = 0; pixel < 64; ++pixel) {
                    if (!(mask & (std::uint64_t{1} << pixel))) continue;
                    if (entry->second[pixel] != kUnchanged)
                        throw std::runtime_error("Overlapping character sector rules");
                    entry->second[pixel] = replacement;
                }
            }
        }
    }
    if (input.get() != std::char_traits<char>::eof())
        throw std::runtime_error("Unexpected trailing character profile data");
    return profile;
}

std::optional<unsigned> CharacterCustomization::identify(
    std::span<const std::uint8_t> vram,
    std::array<std::uint64_t, kTileCount>* tile_hashes) const noexcept {
    if (vram.size() < 0x10000u + kTileCount * kTileBytes) return std::nullopt;
    std::array<unsigned, 4> scores{};
    std::array<std::uint64_t, kTileCount> seen{};
    unsigned seen_count{};
    for (unsigned index = 0; index < kTileCount; ++index) {
        const auto tile = vram.subspan(0x10000u + index * kTileBytes, kTileBytes);
        if (std::all_of(tile.begin(), tile.end(), [](auto byte) { return byte == 0; })) continue;
        const auto hash = fingerprint_tile(tile);
        if (tile_hashes) (*tile_hashes)[index] = hash;
        if (std::find(seen.begin(), seen.begin() + seen_count, hash) != seen.begin() + seen_count) continue;
        seen[seen_count++] = hash;
        for (unsigned form = 0; form < forms.size(); ++form)
            scores[form] += std::binary_search(forms[form].tile_hashes.begin(), forms[form].tile_hashes.end(), hash);
    }
    unsigned winner{}, runner_up{};
    for (unsigned form = 0; form < forms.size(); ++form) {
        if (scores[form] > scores[winner]) winner = form;
    }
    for (unsigned form = 0; form < forms.size(); ++form) {
        if (form != winner) runner_up = std::max(runner_up, scores[form]);
    }
    if (scores[winner] < 2 || scores[winner] == runner_up) return std::nullopt;
    return winner;
}

bool CharacterCustomization::has_sector_colors(unsigned form) const noexcept {
    return form < forms.size() && !forms[form].sector_colors.empty();
}

std::uint16_t CharacterCustomization::color(unsigned form, std::uint16_t attr2, bool color256,
                                            unsigned palette_index, std::uint16_t original) const noexcept {
    if (form >= forms.size() || color256 || (attr2 >> 12u) != 0u ||
        (attr2 & 1023u) >= kTileCount || palette_index == 0 || palette_index >= 16u ||
        !(forms[form].color_mask & (1u << palette_index)))
        return original;
    return forms[form].colors[palette_index];
}

std::uint16_t CharacterCustomization::sector_color(unsigned form, std::uint16_t attr2,
                                                   bool color256, std::uint64_t hash,
                                                   unsigned pixel,
                                                   std::uint16_t original) const noexcept {
    if (form >= forms.size() || color256 || (attr2 >> 12u) != 0u ||
        (attr2 & 1023u) >= kTileCount || pixel >= 64u)
        return original;
    const auto found = forms[form].sector_colors.find(hash);
    if (found == forms[form].sector_colors.end()) return original;
    const auto replacement = found->second[pixel];
    return replacement == kUnchanged ? original : replacement;
}

} // namespace mq3::cpu
