#pragma once
#include "native_memory.hpp"
namespace mq3::x64 {
// Stable runtime operation descriptor, independent of decoder.
struct MemoryOperation {
    unsigned condition, rn, rd, offset, flags;
};
// Returns the duplicated Thumb prefetch word for reads of unused memory from Game Pak code.
std::optional<std::uint32_t> thumb_rom_open_bus(const cpu::GuestMemory& memory,
                                               std::uint32_t pc, std::uint32_t address) noexcept;
MemoryEntry bind_memory_operation(MemoryOperation op, cpu::Isa isa = cpu::Isa::Arm);
}
