#include "instruction_decoder.hpp"
#include "ir.hpp"
#include "x64_translator.hpp"

#include <cstdint>
#include <iostream>
#include <vector>

namespace {
int failures = 0;
void expect(bool ok, const char* name) {
    if (!ok) { std::cerr << "FAIL: " << name << '\n'; ++failures; }
}
}

int main() {
    using namespace mq3;
    ir::BasicBlock block;
    block.isa = cpu::Isa::Arm;
    // MOV r0,#5; ADD r1,r0,#7; SUB r2,r1,r0; ADD r3,r1,r2
    for (const auto word : {0xE3A00005u, 0xE2801007u, 0xE0412000u, 0xE0813002u}) {
        auto decoded = cpu::decode_arm(word, 0x08000000u +
            static_cast<std::uint32_t>(block.instructions.size() * 4u));
        block.instructions.push_back(ir::lower(decoded));
    }
    const auto translated = x64::translate_block(block);
    expect(translated.translated_instructions == 4u, "four ARM instructions translated");
    expect(translated.rejected_instructions == 0u, "supported ARM subset has no rejects");
    expect(translated.code == std::vector<std::uint8_t>({
        0x41,0xB8,0x05,0x00,0x00,0x00,
        0x45,0x89,0xC1, 0x41,0x81,0xC1,0x07,0x00,0x00,0x00,
        0x45,0x89,0xCA, 0x45,0x29,0xC2,
        0x45,0x89,0xCB, 0x45,0x01,0xD3
    }), "exact machine-code sequence");

    ir::BasicBlock unsupported;
    auto flag_setting = cpu::decode_arm(0xE1B00081u, 0x08000100u); // MOVS r0,r1,LSL #1
    unsupported.instructions.push_back(ir::lower(flag_setting));
    const auto rejected = x64::translate_block(unsupported);
    expect(rejected.translated_instructions == 0u, "flag-setting instruction not emitted");
    expect(rejected.rejected_instructions == 1u, "flag-setting instruction reported");
    expect(rejected.code.empty(), "rejected instruction emits no bytes");

    if (failures) return 1;
    std::cout << "All x64 translator tests passed\n";
    return 0;
}
