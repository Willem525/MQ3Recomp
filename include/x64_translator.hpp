#pragma once

#include "ir.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace mq3::x64 {

struct TranslationResult {
    std::vector<std::uint8_t> code;
    std::size_t translated_instructions{};
    std::size_t rejected_instructions{};
    std::vector<std::string> diagnostics;
};

// Emits a code fragment using a fixed temporary register map:
// guest r0-r7 -> host R8-R15. The caller must provide/save that host state; RAX/RDX are scratch; RCX points to GuestState (CPSR at +64).
// This is not yet a callable function and intentionally rejects instructions
// requiring unsupported flags, PC, memory, or operand-shifter semantics.
TranslationResult translate_block(const ir::BasicBlock& block);

} // namespace mq3::x64
