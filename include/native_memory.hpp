#pragma once
#include "native_block.hpp"
namespace mq3::x64 {
// Hybrid native execution: ALU fragments run as machine code, transfers use checked bus helpers.
using MemoryEntry = std::function<void(cpu::GuestState&, cpu::GuestMemory&)>;
MemoryEntry compile_thumb_helper(const cpu::DecodedInstruction& instruction);
MemoryEntry compile_memory_block(const ir::BasicBlock& block);
void validate_memory_block(const ir::BasicBlock& block);
void execute_native_block(const ir::BasicBlock& block, cpu::GuestState& state, cpu::GuestMemory& memory);
}
