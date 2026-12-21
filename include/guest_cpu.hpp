#pragma once

#include "instruction_decoder.hpp"
#include "guest_memory.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace mq3::cpu {

// Architectural guest state. r15 holds the current/loaded guest PC value;
// the caller remains responsible for block dispatch and instruction sequencing.
struct GuestState {
    std::array<std::uint32_t, 16> r{};
    std::uint32_t cpsr{};
    std::array<std::array<std::uint32_t, 2>, 6> bank_sp_lr{};
    std::array<std::uint32_t, 5> bank_fiq{};
    std::array<std::uint32_t, 5> bank_common{};
    std::array<std::uint32_t, 6> bank_spsr{};
};

struct InterpreterResult {
    std::size_t executed_instructions{};
    std::size_t skipped_instructions{};
    std::size_t rejected_instructions{};
    std::vector<std::string> diagnostics;
};

// Executes the implemented ARM/Thumb reference subset. ARM word LDR/STR and
// ARM LDM/STM support PC transfers with ARM7TDMI pipeline/alignment rules;
// interworking and Thumb POP-to-PC remain unsupported.
InterpreterResult interpret_arm_block(const std::vector<DecodedInstruction>& block,
                                      GuestState& state);

// Memory-enabled overload. The implemented transfer subset is ARM LDR/STR
// and LDRB/STRB against GuestMemory's explicitly mapped RAM regions.
InterpreterResult interpret_arm_block(const std::vector<DecodedInstruction>& block,
                                      GuestState& state, GuestMemory& memory);

InterpreterResult interpret_arm_instruction(const DecodedInstruction& instruction,
                                            GuestState& state, GuestMemory& memory);

} // namespace mq3::cpu
