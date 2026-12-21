#include "gba_rom.hpp"

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace mq3 {
namespace {
constexpr std::size_t kMinimumRomSize = 0xC0;
constexpr std::size_t kTitleOffset = 0xA0;
constexpr std::size_t kGameCodeOffset = 0xAC;
constexpr std::size_t kMakerCodeOffset = 0xB0;
constexpr std::size_t kFixedValueOffset = 0xB2;
constexpr std::size_t kVersionOffset = 0xBC;
constexpr std::size_t kChecksumOffset = 0xBD;
constexpr std::size_t kResetVectorOffset = 0x00;

std::string read_string(const std::vector<std::uint8_t>& data,
                        std::size_t offset, std::size_t length) {
    std::string result;
    for (std::size_t i = 0; i < length && data[offset + i] != 0; ++i) {
        const auto ch = data[offset + i];
        result.push_back((ch >= 32 && ch <= 126) ? static_cast<char>(ch) : '?');
    }
    while (!result.empty() && result.back() == ' ') result.pop_back();
    return result;
}
} // namespace

GbaRom GbaRom::load(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input) throw std::runtime_error("Could not open ROM file: " + path.string());

    const auto end = input.tellg();
    if (end < static_cast<std::streamoff>(kMinimumRomSize))
        throw std::runtime_error("File is too small to contain a GBA cartridge header.");

    if (end > static_cast<std::streamoff>(32 * 1024 * 1024))
        throw std::runtime_error("ROM exceeds 32 MiB cartridge limit.");
    GbaRom rom;
    rom.bytes_.resize(static_cast<std::size_t>(end));
    input.seekg(0, std::ios::beg);
    if (!input.read(reinterpret_cast<char*>(rom.bytes_.data()), end))
        throw std::runtime_error("Failed to read the complete ROM file.");

    const auto& b = rom.bytes_;
    rom.header_.title = read_string(b, kTitleOffset, 12);
    rom.header_.game_code = read_string(b, kGameCodeOffset, 4);
    rom.header_.maker_code = read_string(b, kMakerCodeOffset, 2);
    rom.header_.fixed_value = b[kFixedValueOffset];
    rom.header_.version = b[kVersionOffset];
    rom.header_.header_checksum = b[kChecksumOffset];

    // GBA header checksum: complement of bytes A0..BC plus 0x19.
    std::uint8_t sum = 0;
    for (std::size_t i = 0xA0; i <= 0xBC; ++i)
        sum = static_cast<std::uint8_t>(sum + b[i]);
    rom.header_.calculated_checksum = static_cast<std::uint8_t>(0x100 - sum - 0x19);
    rom.header_.checksum_valid =
        rom.header_.calculated_checksum == rom.header_.header_checksum;

    return rom;
}

std::uint32_t GbaRom::reset_instruction() const {
    if (bytes_.size() < 4) throw std::runtime_error("ROM has no reset vector.");
    const auto* p = bytes_.data() + kResetVectorOffset;
    return static_cast<std::uint32_t>(p[0]) |
           (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[3]) << 24);
}
} // namespace mq3
