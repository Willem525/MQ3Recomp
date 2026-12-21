#pragma once
#include "guest_cpu.hpp"
#include "ir.hpp"
#include <functional>
#include <memory>
namespace mq3::x64 {
// Test harness for a fully supported straight-line block. Throws on rejection.
// Terminal ARM B/BL update PC; other instructions do not advance PC.
using NativeEntry = std::function<void(cpu::GuestState&)>;
std::vector<std::uint8_t> emit_callable_block(const ir::BasicBlock& block);
// Trusted locally generated machine code only; equivalent to loading an executable.
NativeEntry load_trusted_code(const std::vector<std::uint8_t>& code);
NativeEntry compile_native_block(const ir::BasicBlock& block);
void execute_native_block(const ir::BasicBlock& block, cpu::GuestState& state);
}
