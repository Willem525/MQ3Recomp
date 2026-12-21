#include "x64_emitter.hpp"

#include <cstdint>
#include <iostream>
#include <vector>

namespace {
int failures = 0;
void expect_bytes(const char* name, const std::vector<std::uint8_t>& actual,
                  const std::vector<std::uint8_t>& expected) {
    if (actual != expected) {
        std::cerr << "FAIL: " << name << "\n  expected:";
        for (auto b : expected) std::cerr << " " << std::hex << static_cast<unsigned>(b);
        std::cerr << "\n  actual:  ";
        for (auto b : actual) std::cerr << " " << std::hex << static_cast<unsigned>(b);
        std::cerr << std::dec << '\n';
        ++failures;
    }
}
}

int main() {
    using mq3::x64::CodeBuffer;
    using mq3::x64::Gpr;
    {
        CodeBuffer code;
        code.mov_r32_imm32(Gpr::Rax, 0x12345678u);
        expect_bytes("mov eax, imm32", code.bytes(), {0xB8, 0x78, 0x56, 0x34, 0x12});
    }
    {
        CodeBuffer code;
        code.mov_r32_imm32(Gpr::R9, 0xAABBCCDDu);
        expect_bytes("mov r9d, imm32", code.bytes(), {0x41, 0xB9, 0xDD, 0xCC, 0xBB, 0xAA});
    }
    {
        CodeBuffer code;
        code.add_r32_r32(Gpr::R8, Gpr::R9);
        expect_bytes("add r8d, r9d", code.bytes(), {0x45, 0x01, 0xC8});
    }
    {
        CodeBuffer code;
        code.sub_r32_r32(Gpr::Rax, Gpr::Rdx);
        expect_bytes("sub eax, edx", code.bytes(), {0x29, 0xD0});
    }
    {
        CodeBuffer code;
        code.xor_r32_r32(Gpr::R15, Gpr::R15);
        code.ret();
        expect_bytes("xor r15d, r15d; ret", code.bytes(), {0x45, 0x31, 0xFF, 0xC3});
    }
    if (failures) return 1;
    std::cout << "All x64 emitter tests passed\n";
    return 0;
}
