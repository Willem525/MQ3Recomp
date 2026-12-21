#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace mq3 {

struct GbaHeader {
    std::string title;
    std::string game_code;
    std::string maker_code;
    std::uint8_t fixed_value{};
    std::uint8_t version{};
    std::uint8_t header_checksum{};
    std::uint8_t calculated_checksum{};
    bool checksum_valid{};
};

class GbaRom {
public:
    static GbaRom load(const std::filesystem::path& path);

    [[nodiscard]] const GbaHeader& header() const noexcept { return header_; }
    [[nodiscard]] std::size_t size() const noexcept { return bytes_.size(); }
    [[nodiscard]] std::uint32_t reset_instruction() const;
    [[nodiscard]] const std::vector<std::uint8_t>& bytes() const noexcept { return bytes_; }

private:
    std::vector<std::uint8_t> bytes_;
    GbaHeader header_;
};

} // namespace mq3
