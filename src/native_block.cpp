#include "native_block.hpp"
#include "x64_translator.hpp"
#include <cstring>
#include <cstddef>
#include <type_traits>
#include <stdexcept>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#elif defined(__linux__)
#include <sys/mman.h>
#endif
namespace mq3::x64 {
std::vector<std::uint8_t> emit_callable_block(const ir::BasicBlock& block) {
#if (defined(_M_X64) || defined(__x86_64__)) && (defined(_WIN32) || defined(__linux__))
    const auto translated = translate_block(block);
    if (block.instructions.empty() || translated.rejected_instructions ||
        translated.translated_instructions != block.instructions.size())
        throw std::runtime_error("Native block rejected");
    static_assert(std::is_standard_layout_v<cpu::GuestState>);
    static_assert(offsetof(cpu::GuestState, r) == 0 && offsetof(cpu::GuestState, cpsr) == 64);
    // RCX is the common guest-state pointer on both ABIs.
    std::vector<std::uint8_t> code{0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57};
#if !defined(_WIN32)
    code.insert(code.end(), {0x48,0x89,0xF9}); // MOV RCX,RDI
#endif
    constexpr unsigned base = 1;
    auto transfer = [&](unsigned opcode) {
        for (unsigned i=0;i<8;++i) {
            code.push_back(0x44); code.push_back(static_cast<std::uint8_t>(opcode));
            code.push_back(static_cast<std::uint8_t>(0x40 | (i<<3) | base));
            code.push_back(static_cast<std::uint8_t>(i*4));
        }
    };
    transfer(0x8B);
    code.insert(code.end(), translated.code.begin(), translated.code.end());
    transfer(0x89);
    code.insert(code.end(), {0x41,0x5F,0x41,0x5E,0x41,0x5D,0x41,0x5C,0xC3});
    return code;
#else
    (void)block;
    throw std::runtime_error("Unsupported host");
#endif
}
NativeEntry compile_native_block(const ir::BasicBlock& block) { return load_trusted_code(emit_callable_block(block)); }
void execute_native_block(const ir::BasicBlock& block, cpu::GuestState& state) { compile_native_block(block)(state); }
}
