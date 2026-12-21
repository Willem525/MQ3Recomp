#pragma once
#include "gba_rom.hpp"
#include <span>
#include <string>
namespace mq3 {
std::string sha256(std::span<const std::uint8_t> bytes);
void require_target_rom(const GbaRom& rom);
}
