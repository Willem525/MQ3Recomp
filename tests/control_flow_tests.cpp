#include "control_flow.hpp"

#include <cstdlib>
#include <iostream>
#include <vector>

namespace {
int failures = 0;
void check(bool ok, const char* message) {
    if (!ok) { std::cerr << "FAIL: " << message << '\n'; ++failures; }
}
void put32(std::vector<std::uint8_t>& rom, std::size_t offset, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) rom[offset + i] = static_cast<std::uint8_t>(value >> (i * 8));
}
}

int main() {
    using namespace mq3::analysis;
    constexpr std::uint32_t base = 0x08000000u;
    std::vector<std::uint8_t> rom(64, 0);
    // B +0 -> base+8; then MOV; BX LR at target.
    put32(rom, 0, 0xEA000000u);
    put32(rom, 4, 0xE3A00001u);
    put32(rom, 8, 0xE12FFF1Eu);
    auto direct = analyze_arm(rom, base);
    check(direct.decoded_instructions == 2, "direct branch discovers target block");
    check(direct.blocks.size() == 2, "direct branch creates two blocks");
    check(direct.edges.size() == 1 && direct.edges[0].to == base + 8,
          "direct branch edge target");

    // BEQ +0 with fallthrough; two reachable blocks.
    std::fill(rom.begin(), rom.end(), 0);
    put32(rom, 0, 0x0A000000u);
    put32(rom, 4, 0xE12FFF1Eu);
    auto conditional = analyze_arm(rom, base);
    check(conditional.edges.size() == 2, "conditional branch has true and false edges");
    check(conditional.edges[0].kind == "conditional-true" &&
          conditional.edges[1].kind == "conditional-false", "conditional edge labels");

    // LDR r0, [pc, #0] loads a Thumb-tagged ROM pointer from base+8; BX r0.
    std::fill(rom.begin(), rom.end(), 0);
    put32(rom, 0, 0xE59F0000u);
    put32(rom, 4, 0xE12FFF10u);
    put32(rom, 8, base + 0x11u);
    auto bx_literal = analyze_arm(rom, base);
    check(bx_literal.edges.size() == 1 && bx_literal.edges[0].to == base + 0x10u &&
          bx_literal.edges[0].kind == "indirect-to-thumb",
          "literal-loaded BX resolves Thumb target and state bit");

    auto bad_alignment = analyze_arm(rom, base + 2);
    check(bad_alignment.blocks.empty() && !bad_alignment.diagnostics.empty(),
          "unaligned entry rejected");
    AnalyzerOptions limited; limited.max_instructions = 1;
    auto capped = analyze_arm(rom, base, limited);
    check(capped.decoded_instructions <= 1, "instruction limit enforced");

    // ARM literal pointer -> BX -> Thumb code. Thumb MOV then BX LR.
    std::fill(rom.begin(), rom.end(), 0);
    put32(rom, 0, 0xE59F0000u); // LDR r0, [pc, #0]
    put32(rom, 4, 0xE12FFF10u); // BX r0
    put32(rom, 8, base + 0x11u);
    rom[0x10] = 0x01u; rom[0x11] = 0x20u; // MOV r0, #1
    rom[0x12] = 0x70u; rom[0x13] = 0x47u; // BX lr
    auto mixed = analyze_mixed(rom, base, mq3::cpu::Isa::Arm);
    check(mixed.blocks.size() == 2, "ARM BX discovers Thumb basic block");
    check(mixed.decoded_instructions == 4, "mixed traversal decodes ARM and Thumb instructions");
    check(mixed.edges.size() == 1 && mixed.edges[0].kind == "indirect-to-thumb",
          "mixed CFG records ARM-to-Thumb transition");
    check(mixed.blocks.size() == 2 && mixed.blocks[1].isa == mq3::cpu::Isa::Thumb,
          "discovered block retains Thumb ISA state");

    // Thumb literal load -> BX R0 must preserve R0 through the BX encoding.
    std::fill(rom.begin(), rom.end(), 0);
    rom[0] = 0x00u; rom[1] = 0x48u; // LDR r0, [pc, #0]
    rom[2] = 0x00u; rom[3] = 0x47u; // BX r0
    put32(rom, 4, base + 0x11u);
    rom[0x10] = 0x01u; rom[0x11] = 0x20u;
    rom[0x12] = 0x70u; rom[0x13] = 0x47u;
    auto thumb_bx = analyze_mixed(rom, base, mq3::cpu::Isa::Thumb);
    check(thumb_bx.blocks.size() == 2 && thumb_bx.blocks[1].start == base + 0x10u,
          "Thumb literal-loaded BX R0 discovers its target");

    // ARM immediate arithmetic computes an indirect branch destination.
    std::fill(rom.begin(), rom.end(), 0);
    put32(rom, 0, 0xE59F0004u); // LDR r0, [pc, #4] -> literal at base+0x0C
    put32(rom, 4, 0xE2800010u); // ADD r0, r0, #0x10
    put32(rom, 8, 0xE12FFF10u); // BX r0 -> Thumb base+0x30
    put32(rom, 12, base + 0x21u); // Thumb-tagged pointer; arithmetic adds 0x10
    rom[0x30] = 0x70u; rom[0x31] = 0x47u; // BX lr in Thumb state
    auto computed_bx = analyze_mixed(rom, base, mq3::cpu::Isa::Arm);
    check(computed_bx.resolved_indirect_branches == 1,
          "constant arithmetic resolves an ARM indirect branch");
    check(computed_bx.edges.size() == 1 && computed_bx.edges[0].to == base + 0x30u &&
          computed_bx.edges[0].kind == "indirect-to-thumb",
          "computed indirect branch uses evaluated register value and Thumb state");

    // Thumb literal load plus arithmetic computes an indirect Thumb target.
    std::fill(rom.begin(), rom.end(), 0);
    rom[0] = 0x01u; rom[1] = 0x48u; // LDR r0, [pc, #4] -> base+8
    rom[2] = 0x10u; rom[3] = 0x30u; // ADD r0, #0x10
    rom[4] = 0x00u; rom[5] = 0x47u; // BX r0
    put32(rom, 8, base + 0x21u);
    rom[0x30] = 0x70u; rom[0x31] = 0x47u; // BX lr
    auto thumb_computed_bx = analyze_mixed(rom, base, mq3::cpu::Isa::Thumb);
    check(thumb_computed_bx.resolved_indirect_branches == 1,
          "Thumb literal and arithmetic resolve an indirect branch");
    check(thumb_computed_bx.edges.size() == 1 && thumb_computed_bx.edges[0].to == base + 0x30u &&
          thumb_computed_bx.edges[0].kind == "indirect-to-thumb",
          "computed Thumb indirect branch preserves execution state");

    // Thumb conditional branch splits taken and fallthrough paths.
    std::fill(rom.begin(), rom.end(), 0);
    rom[0] = 0x00u; rom[1] = 0xD0u; // BEQ +0 (target = base+4)
    rom[2] = 0x70u; rom[3] = 0x47u; // BX lr fallthrough
    rom[4] = 0x70u; rom[5] = 0x47u; // BX lr target
    auto thumb_cond = analyze_mixed(rom, base, mq3::cpu::Isa::Thumb);
    check(thumb_cond.edges.size() == 2, "Thumb conditional branch creates two edges");

    // A literal-loaded value must survive a direct CFG edge into the next block.
    std::fill(rom.begin(), rom.end(), 0);
    put32(rom, 0, 0xE59F0008u); // LDR r0, [pc, #8] -> literal at base+0x10
    put32(rom, 4, 0xEA000000u); // B to base+0x0C
    put32(rom, 8, 0xE1A00000u); // unreachable NOP padding
    put32(rom, 12, 0xE12FFF10u); // BX r0, unresolved during local decode
    put32(rom, 16, base + 0x21u); // Thumb-tagged constant
    auto inter_block = analyze_mixed(rom, base, mq3::cpu::Isa::Arm);
    bool target_received_constant = false;
    for (const auto& block : inter_block.blocks)
        if (block.start == base + 12u && block.isa == mq3::cpu::Isa::Arm)
            target_received_constant = block.incoming_known_registers == 1u;
    check(target_received_constant,
          "inter-block dataflow carries a proven constant across a direct branch");
    check(inter_block.inter_block_dataflow_iterations >= 2u,
          "inter-block dataflow processes predecessor and successor blocks");

    if (failures) return EXIT_FAILURE;
    std::cout << "All control-flow tests passed.\n";
    return EXIT_SUCCESS;
}
