#include "ir.hpp"

#include <cstdlib>
#include <iostream>
#include <vector>

int main() {
    using namespace mq3;
    int failures = 0;
    auto check = [&](bool ok, const char* message) {
        if (!ok) { std::cerr << "FAIL: " << message << '\n'; ++failures; }
    };

    const auto mov = cpu::decode_arm(0xE3A0002Au, 0x08000000u);
    const auto move_ir = ir::lower(mov);
    check(move_ir.op == ir::Op::IntegerAlu, "ARM MOV lowers to integer ALU");
    check(move_ir.source.raw == mov.raw, "IR preserves encoding");
    check(!move_ir.terminates_block, "ALU does not terminate block");
    check((move_ir.registers_written & 1u) != 0 && move_ir.registers_read == 0,
          "ARM MOV records destination without a false source register");
    check(!move_ir.reads_flags && !move_ir.writes_flags,
          "ARM MOV without S bit does not consume or update flags");

    const auto movs = cpu::decode_arm(0xE3B0002Au, 0x08000004u);
    const auto movs_ir = ir::lower(movs);
    check(movs_ir.writes_flags, "ARM MOVS records CPSR flag writes");
    const auto move_eq = cpu::decode_arm(0x03A0002Au, 0x08000008u);
    check(ir::lower(move_eq).reads_flags, "conditional ARM instruction reads condition flags");

    const auto ldrb = cpu::decode_arm(0xE5D21004u, 0x0800000Cu);
    const auto ldrb_ir = ir::lower(ldrb);
    check(ldrb_ir.memory.present && ldrb_ir.memory.load &&
          ldrb_ir.memory.width == ir::MemoryWidth::Byte,
          "ARM LDRB exposes byte load semantics");
    check((ldrb_ir.registers_read & (1u << 2)) != 0 &&
          (ldrb_ir.registers_written & (1u << 1)) != 0,
          "ARM LDRB records base read and destination write");

    const auto ldrh = cpu::decode_thumb(0x8808u, 0x08000010u);
    const auto ldrh_ir = ir::lower(ldrh);
    check(ldrh_ir.memory.present && ldrh_ir.memory.width == ir::MemoryWidth::Halfword,
          "Thumb immediate LDRH is classified as halfword access");
    const auto literal = cpu::decode_thumb(0x4801u, 0x08000020u);
    const auto literal_ir = ir::lower(literal);
    check(literal_ir.memory.base_register == 15 && literal_ir.memory.width == ir::MemoryWidth::Word,
          "Thumb literal load exposes PC-relative word access");

    const auto push = cpu::decode_thumb(0xB503u, 0x08000024u);
    const auto push_ir = ir::lower(push);
    check(push_ir.memory.present && push_ir.memory.base_register == 13 &&
          push_ir.memory.writeback && push_ir.memory.displacement == 12,
          "Thumb PUSH exposes stack base, writeback, and transfer size");

    const auto branch = cpu::decode_arm(0xEA000000u, 0x08000004u);
    const auto branch_ir = ir::lower(branch);
    check(branch_ir.op == ir::Op::Branch && branch_ir.terminates_block,
          "B lowers to terminating branch");

    const auto literal_load = cpu::decode_thumb(0x4800u, 0x08000000u);
    check(ir::lower(literal_load).op == ir::Op::Load, "Thumb literal load lowers to load");

    std::vector<cpu::DecodedInstruction> source{mov, branch, cpu::DecodedInstruction{}};
    const auto single_block = ir::lower_block(source);
    check(single_block.instructions.size() == 3, "one IR instruction per source");
    check(single_block.rejected == 1, "unknown source retained and counted");
    check(single_block.source_decoded_instructions == 3, "source count preserved");

    analysis::AnalysisResult cfg;
    cfg.decoded_instructions = 3;
    cfg.unrecognized_instructions = 1;
    cfg.blocks.push_back(analysis::BasicBlock{
        cpu::Isa::Arm, 0x08000000u, 0x08000008u, {mov, branch}, true, 0});
    cfg.blocks.push_back(analysis::BasicBlock{
        cpu::Isa::Thumb, 0x08000020u, 0x08000022u, {literal_load}, false, 1});
    cfg.edges.push_back(analysis::ControlFlowEdge{0x08000000u, 0x08000020u, "branch"});
    cfg.diagnostics.emplace_back("synthetic CFG diagnostic");

    const auto program = ir::lower_analysis(cfg);
    check(program.blocks.size() == 2, "CFG blocks are lowered");
    check(program.blocks[0].start == 0x08000000u && program.blocks[0].end == 0x08000008u,
          "block address range is preserved");
    check(program.blocks[0].isa == cpu::Isa::Arm && program.blocks[1].isa == cpu::Isa::Thumb,
          "mixed ARM/Thumb state is preserved");
    check(program.blocks[0].terminated, "block termination metadata is preserved");
    check(program.blocks[0].instructions.size() == 2 &&
          program.blocks[0].instructions[1].op == ir::Op::Branch,
          "instructions retain order and lower individually");
    check(program.edges.size() == 1 && program.edges[0].from == 0x08000000u &&
          program.edges[0].to == 0x08000020u && program.edges[0].kind == "branch",
          "CFG edge endpoints and kind are preserved");
    check(program.source_decoded_instructions == 3 &&
          program.source_unrecognized_instructions == 1,
          "analysis counters are preserved");
    check(!program.diagnostics.empty() &&
          program.diagnostics.front() == "synthetic CFG diagnostic",
          "analysis diagnostics are propagated");

    if (failures) return EXIT_FAILURE;
    std::cout << "All IR tests passed.\n";
    return EXIT_SUCCESS;
}
