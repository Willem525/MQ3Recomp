#include "instruction_decoder.hpp"

#include <cstdlib>
#include <iostream>

using namespace mq3::cpu;

namespace {
int failures = 0;
void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}
}

int main() {
    // ARM branch and condition metadata.
    auto arm_b = decode_arm(0xEA00002Eu, 0x08000000u);
    check(arm_b.recognized && arm_b.kind == InstructionKind::Branch, "ARM B recognized");
    check(arm_b.target && *arm_b.target == 0x080000C0u, "ARM B target calculation");
    check(arm_b.flow == FlowKind::DirectBranch, "ARM B flow classification");
    check(arm_b.condition == 0xEu, "ARM AL condition");

    auto arm_bl = decode_arm(0x1BFFFFFEu, 0x08000100u);
    check(arm_bl.kind == InstructionKind::BranchLink, "conditional ARM BL recognized");
    check(arm_bl.condition == 1u, "conditional ARM BL condition retained");
    check(arm_bl.target && *arm_bl.target == 0x08000100u, "ARM BL negative target");
    check(arm_bl.flow == FlowKind::Call, "ARM BL call classification");

    auto arm_beq = decode_arm(0x0A000000u, 0x08000000u);
    check(arm_beq.flow == FlowKind::ConditionalBranch, "conditional ARM B flow classification");

    auto arm_bx = decode_arm(0xE12FFF1Eu, 0x08000000u);
    check(arm_bx.kind == InstructionKind::BranchExchange, "ARM BX recognized");
    check(arm_bx.rm && *arm_bx.rm == 14u, "ARM BX Rm decoded");
    check(arm_bx.flow == FlowKind::IndirectBranch, "ARM BX indirect flow");

    // MOV r0, #1; ADD r2, r1, #3; SUBS r4, r4, r5.
    auto arm_mov = decode_arm(0xE3A00001u, 0x08000000u);
    check(arm_mov.kind == InstructionKind::DataProcessing && arm_mov.mnemonic == "mov", "ARM MOV opcode");
    check(arm_mov.rd && *arm_mov.rd == 0u, "ARM MOV Rd");
    check(arm_mov.immediate_operand && arm_mov.immediate_value && *arm_mov.immediate_value == 1u,
          "ARM rotated immediate operand");
    auto arm_add = decode_arm(0xE2812003u, 0x08000000u);
    check(arm_add.mnemonic == "add" && arm_add.rn && *arm_add.rn == 1u, "ARM ADD Rn");
    check(arm_add.rd && *arm_add.rd == 2u && arm_add.immediate_value && *arm_add.immediate_value == 3u,
          "ARM ADD Rd and immediate");
    auto arm_subs = decode_arm(0xE0544005u, 0x08000000u);
    check(arm_subs.mnemonic == "sub" && arm_subs.set_flags, "ARM SUBS flags");

    auto arm_ldr = decode_arm(0xE5900004u, 0x08000000u);
    check(arm_ldr.kind == InstructionKind::SingleDataTransfer && arm_ldr.load, "ARM LDR recognized");
    check(arm_ldr.rn && *arm_ldr.rn == 0u && arm_ldr.rd && *arm_ldr.rd == 0u,
          "ARM LDR registers");
    check(arm_ldr.offset && *arm_ldr.offset == 4u, "ARM LDR offset");

    auto arm_stm = decode_arm(0xE8BD800Fu, 0x08000000u);
    check(arm_stm.kind == InstructionKind::BlockDataTransfer && arm_stm.load,
          "ARM LDM register list family");
    check(arm_stm.register_list && *arm_stm.register_list == 0x800Fu, "ARM register list");

    auto arm_mul = decode_arm(0xE0000291u, 0x08000000u);
    check(arm_mul.kind == InstructionKind::Multiply && arm_mul.mnemonic == "mul", "ARM MUL");
    check(arm_mul.rd && *arm_mul.rd == 0u && arm_mul.rm && *arm_mul.rm == 1u,
          "ARM MUL operands");

    auto arm_swi = decode_arm(0xEF000008u, 0x08000000u);
    check(arm_swi.flow == FlowKind::SoftwareInterrupt && arm_swi.immediate && *arm_swi.immediate == 8,
          "ARM SWI immediate");

    auto arm_shift = decode_arm(0xE1A00101u, 0x08000000u); // MOV r0, r1, LSL #2
    check(arm_shift.kind == InstructionKind::DataProcessing && arm_shift.rm && *arm_shift.rm == 1u,
          "ARM register operand decoded");
    check(arm_shift.shift_type == ShiftType::Lsl && arm_shift.shift_amount && *arm_shift.shift_amount == 2u,
          "ARM immediate shift decoded");

    auto arm_ldrh = decode_arm(0xE1D100B2u, 0x08000000u); // LDRH r0, [r1, #2]
    check(arm_ldrh.kind == InstructionKind::HalfwordTransfer && arm_ldrh.load,
          "ARM LDRH family decoded");
    check(arm_ldrh.offset && *arm_ldrh.offset == 2u && arm_ldrh.signed_transfer == false,
          "ARM LDRH offset and signedness");

    auto arm_ldrsb = decode_arm(0xE1D100D2u, 0x08000000u); // LDRSB r0, [r1, #2]
    check(arm_ldrsb.kind == InstructionKind::HalfwordTransfer && arm_ldrsb.load,
          "ARM LDRSB family decoded");
    check(arm_ldrsb.signed_transfer && arm_ldrsb.byte_transfer,
          "ARM LDRSB signed-byte metadata");

    // Thumb branch targets.
    auto thumb_b = decode_thumb(0xE008u, 0x08000000u);
    check(thumb_b.kind == InstructionKind::UnconditionalBranch, "Thumb B recognized");
    check(thumb_b.target && *thumb_b.target == 0x08000014u, "Thumb B target calculation");
    auto thumb_beq = decode_thumb(0xD002u, 0x08000020u);
    check(thumb_beq.kind == InstructionKind::ConditionalBranch, "Thumb conditional branch");
    check(thumb_beq.condition == 0u && thumb_beq.target && *thumb_beq.target == 0x08000028u,
          "Thumb conditional target and condition");

    auto thumb_mov = decode_thumb(0x2007u, 0x08000000u);
    check(thumb_mov.mnemonic == "mov" && thumb_mov.rd && *thumb_mov.rd == 0u,
          "Thumb MOV immediate");
    check(thumb_mov.immediate_value && *thumb_mov.immediate_value == 7u, "Thumb MOV immediate value");

    auto thumb_alu = decode_thumb(0x4048u, 0x08000000u); // EOR r0, r1
    check(thumb_alu.kind == InstructionKind::DataProcessingRegister && thumb_alu.mnemonic == "eor",
          "Thumb register ALU opcode");
    check(thumb_alu.rd && *thumb_alu.rd == 0u && thumb_alu.rm && *thumb_alu.rm == 1u,
          "Thumb register ALU operands");

    auto thumb_bx = decode_thumb(0x4700u, 0x08000000u); // BX r0
    check(thumb_bx.kind == InstructionKind::HighRegisterOperation &&
          thumb_bx.flow == FlowKind::IndirectBranch, "Thumb BX indirect flow");

    auto thumb_add = decode_thumb(0x1C88u, 0x08000000u);
    check(thumb_add.kind == InstructionKind::AddSubtract && thumb_add.mnemonic == "add",
          "Thumb ADD small immediate");

    auto thumb_ldr = decode_thumb(0x4801u, 0x08000000u);
    check(thumb_ldr.kind == InstructionKind::LiteralLoad, "Thumb literal LDR recognized");
    check(thumb_ldr.target && *thumb_ldr.target == 0x08000008u, "Thumb literal pool address");

    auto thumb_push = decode_thumb(0xB50Fu, 0x08000000u);
    check(thumb_push.kind == InstructionKind::PushPop && !thumb_push.load, "Thumb PUSH");
    check(thumb_push.register_list && *thumb_push.register_list == 0x0Fu, "Thumb PUSH register list");

    // Thumb BL pair: prefix 0xF000, suffix 0xF800 -> target address + 4.
    auto thumb_bl = decode_thumb(0xF000u, 0x08000040u, 0xF800u);
    check(thumb_bl.kind == InstructionKind::ThumbLongBranchSuffix, "Thumb BL pair recognized");
    check(thumb_bl.size == 4 && thumb_bl.target && *thumb_bl.target == 0x08000044u,
          "Thumb BL pair length and target");

    // ARM condition 0xF is not a normal ARM7TDMI conditional instruction.
    auto arm_nv = decode_arm(0xFA000000u, 0x08000000u);
    check(arm_nv.kind == InstructionKind::Undefined && !arm_nv.recognized,
          "ARM NV/reserved encoding not accepted as ordinary ARM instruction");

    if (failures) {
        std::cerr << failures << " decoder test(s) failed.\n";
        return EXIT_FAILURE;
    }
    std::cout << "All decoder tests passed.\n";
    return EXIT_SUCCESS;
}
