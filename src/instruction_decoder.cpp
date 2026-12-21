#include "instruction_decoder.hpp"

#include <cstdint>

namespace mq3::cpu {
namespace {
std::int32_t sign_extend(std::uint32_t value, unsigned bits) {
    const std::uint32_t mask = (1u << bits) - 1u;
    const std::uint32_t sign = 1u << (bits - 1u);
    std::int64_t result = static_cast<std::int64_t>(value & mask);
    if ((value & sign) != 0) result -= (std::int64_t{1} << bits);
    return static_cast<std::int32_t>(result);
}

DecodedInstruction base(Isa isa, std::uint32_t raw, std::uint32_t address,
                        std::uint8_t size, InstructionKind kind,
                        std::string_view mnemonic) {
    DecodedInstruction d;
    d.isa = isa;
    d.raw = raw;
    d.address = address;
    d.size = size;
    d.kind = kind;
    d.mnemonic = mnemonic;
    d.recognized = true;
    return d;
}

ShiftType arm_shift(std::uint8_t type) {
    switch (type & 3u) {
    case 0: return ShiftType::Lsl;
    case 1: return ShiftType::Lsr;
    case 2: return ShiftType::Asr;
    default: return ShiftType::Ror;
    }
}

std::uint32_t ror32(std::uint32_t value, unsigned amount) {
    amount &= 31u;
    if (amount == 0) return value;
    return (value >> amount) | (value << (32u - amount));
}

void decode_arm_operand2(DecodedInstruction& d, std::uint32_t insn) {
    if ((insn & (1u << 25)) != 0) {
        const auto imm8 = insn & 0xFFu;
        const auto rotate = ((insn >> 8) & 0xFu) * 2u;
        d.immediate_operand = true;
        d.immediate_value = ror32(imm8, rotate);
        d.shift_amount = static_cast<std::uint8_t>(rotate);
        d.shift_type = rotate == 0u ? ShiftType::None : ShiftType::Ror;
        return;
    }

    d.rm = static_cast<std::uint8_t>(insn & 0xFu);
    const bool by_register = (insn & (1u << 4)) != 0;
    d.shift_by_register = by_register;
    d.shift_type = arm_shift(static_cast<std::uint8_t>((insn >> 5) & 3u));
    if (by_register) {
        d.rs = static_cast<std::uint8_t>((insn >> 8) & 0xFu);
    } else {
        auto amount = static_cast<std::uint8_t>((insn >> 7) & 0x1Fu);
        if (amount == 0 && d.shift_type == ShiftType::Ror)
            d.shift_type = ShiftType::Rrx;
        d.shift_amount = amount;
    }
}

constexpr const char* kArmDataOps[16] = {
    "and", "eor", "sub", "rsb", "add", "adc", "sbc", "rsc",
    "tst", "teq", "cmp", "cmn", "orr", "mov", "bic", "mvn"
};
constexpr const char* kThumbAluOps[16] = {
    "and", "eor", "lsl", "lsr", "asr", "adc", "sbc", "ror",
    "tst", "neg", "cmp", "cmn", "orr", "mul", "bic", "mvn"
};
} // namespace

DecodedInstruction decode_arm(std::uint32_t insn, std::uint32_t address) {
    const auto cond = static_cast<std::uint8_t>(insn >> 28);
    DecodedInstruction d;
    d.isa = Isa::Arm;
    d.address = address;
    d.raw = insn;
    d.size = 4;
    d.condition = cond;

    if (cond == 0xFu) {
        d.kind = InstructionKind::Undefined;
        d.mnemonic = "unconditional/undefined-on-ARM7TDMI";
        return d;
    }

    // PSR transfers overlap the data-processing encoding space. Fail closed
    // until banked registers and privileged CPSR/SPSR writes are implemented.
    if ((insn & 0x0FB0FFF0u) == 0x0120F000u ||
        (insn & 0x0FB0F000u) == 0x0320F000u) {
        d.mnemonic = "msr"; return d;
    }
    if ((insn & 0x0FBF0FFFu) == 0x010F0000u) {
        d.mnemonic = "mrs"; return d;
    }

    if ((insn & 0x0FFFFFF0u) == 0x012FFF10u) {
        d = base(Isa::Arm, insn, address, 4, InstructionKind::BranchExchange, "bx");
        d.condition = cond;
        d.rm = static_cast<std::uint8_t>(insn & 0xFu);
        d.flow = FlowKind::IndirectBranch;
    } else if ((insn & 0x0FFFFFF0u) == 0x012FFF30u) {
        d = base(Isa::Arm, insn, address, 4, InstructionKind::BranchLinkExchange, "blx");
        d.condition = cond;
        d.rm = static_cast<std::uint8_t>(insn & 0xFu);
        d.flow = FlowKind::Call;
    } else if ((insn & 0x0E000000u) == 0x0A000000u) {
        const bool link = (insn & (1u << 24)) != 0;
        d = base(Isa::Arm, insn, address, 4,
                 link ? InstructionKind::BranchLink : InstructionKind::Branch,
                 link ? "bl" : "b");
        d.condition = cond;
        const auto offset = sign_extend(insn & 0x00FFFFFFu, 24) * 4;
        d.immediate = offset;
        d.target = static_cast<std::uint32_t>(address + 8u + static_cast<std::uint32_t>(offset));
        d.flow = link ? FlowKind::Call : (cond == 0xEu ? FlowKind::DirectBranch : FlowKind::ConditionalBranch);
    } else if ((insn & 0x0F000000u) == 0x0F000000u) {
        d = base(Isa::Arm, insn, address, 4, InstructionKind::SoftwareInterrupt, "swi");
        d.condition = cond;
        d.immediate = static_cast<std::int32_t>(insn & 0x00FFFFFFu);
        d.flow = FlowKind::SoftwareInterrupt;
    } else if ((insn & 0x0F8000F0u) == 0x00800090u) {
        const auto variant = (insn >> 21u) & 3u;
        constexpr const char* names[]{"umull", "umlal", "smull", "smlal"};
        d = base(Isa::Arm, insn, address, 4, InstructionKind::LongMultiply, names[variant]);
        d.condition = cond;
        d.accumulate = (variant & 1u) != 0u;
        d.set_flags = (insn & (1u << 20u)) != 0u;
        d.rn = (insn >> 16u) & 15u; // RdHi
        d.rd = (insn >> 12u) & 15u; // RdLo
        d.rs = (insn >> 8u) & 15u;
        d.rm = insn & 15u;
    } else if ((insn & 0x0FC000F0u) == 0x00000090u) {
        const bool mla = (insn & (1u << 21)) != 0;
        d = base(Isa::Arm, insn, address, 4, InstructionKind::Multiply, mla ? "mla" : "mul");
        d.condition = cond;
        d.accumulate = mla;
        d.set_flags = (insn & (1u << 20)) != 0;
        d.rd = static_cast<std::uint8_t>((insn >> 16) & 0xFu);
        d.rn = mla ? std::optional<std::uint8_t>(static_cast<std::uint8_t>((insn >> 12) & 0xFu)) : std::nullopt;
        d.rs = static_cast<std::uint8_t>((insn >> 8) & 0xFu);
        d.rm = static_cast<std::uint8_t>(insn & 0xFu);
    } else if ((insn & 0x0FB00FF0u) == 0x01000090u) {
        d = base(Isa::Arm, insn, address, 4, InstructionKind::Swap, "swp");
        d.condition = cond;
        d.byte_transfer = (insn & (1u << 22)) != 0;
        d.rn = static_cast<std::uint8_t>((insn >> 16) & 0xFu);
        d.rd = static_cast<std::uint8_t>((insn >> 12) & 0xFu);
        d.rm = static_cast<std::uint8_t>(insn & 0xFu);
    } else if ((insn & 0x0E000090u) == 0x00000090u) {
        const auto sh = static_cast<std::uint8_t>((insn >> 5) & 3u);
        if (sh == 0) {
            d.kind = InstructionKind::Unrecognized;
            d.mnemonic = "invalid-halfword-transfer";
            return d;
        }
        d = base(Isa::Arm, insn, address, 4, InstructionKind::HalfwordTransfer, "halfword-transfer");
        d.condition = cond;
        d.pre_index = (insn & (1u << 24)) != 0;
        d.add_offset = (insn & (1u << 23)) != 0;
        const bool immediate = (insn & (1u << 22)) != 0;
        d.writeback = (insn & (1u << 21)) != 0 || !d.pre_index;
        d.load = (insn & (1u << 20)) != 0;
        d.rn = static_cast<std::uint8_t>((insn >> 16) & 0xFu);
        d.rd = static_cast<std::uint8_t>((insn >> 12) & 0xFu);
        d.signed_transfer = (sh == 2u || sh == 3u);
        d.byte_transfer = (sh == 2u);
        d.halfword_transfer = (sh == 1u || sh == 3u);
        d.opcode = sh;
        if (immediate) d.offset = (((insn >> 4) & 0xF0u) | (insn & 0xFu));
        else d.rm = static_cast<std::uint8_t>(insn & 0xFu);
        d.mnemonic = sh == 1u ? "ldrh/strh" : (sh == 2u ? "ldrsb" : "ldrsh");
    } else if ((insn & 0x0C000000u) == 0x00000000u) {
        // Data-processing instructions. The multiply/swap/halfword encodings were
        // removed by the more-specific cases above.
        const auto opcode = static_cast<std::uint8_t>((insn >> 21) & 0xFu);
        const bool test_op = opcode >= 8u && opcode <= 11u;
        d = base(Isa::Arm, insn, address, 4, InstructionKind::DataProcessing, kArmDataOps[opcode]);
        d.condition = cond;
        d.opcode = opcode;
        d.set_flags = (insn & (1u << 20)) != 0 || test_op;
        if (opcode != 13u && opcode != 15u)
            d.rn = static_cast<std::uint8_t>((insn >> 16) & 0xFu);
        if (!test_op) d.rd = static_cast<std::uint8_t>((insn >> 12) & 0xFu);
        decode_arm_operand2(d, insn);
    } else if ((insn & 0x0C000000u) == 0x04000000u) {
        d = base(Isa::Arm, insn, address, 4, InstructionKind::SingleDataTransfer, "ldr/str");
        d.condition = cond;
        d.pre_index = (insn & (1u << 24)) != 0;
        d.add_offset = (insn & (1u << 23)) != 0;
        d.byte_transfer = (insn & (1u << 22)) != 0;
        d.writeback = (insn & (1u << 21)) != 0 || !d.pre_index;
        d.load = (insn & (1u << 20)) != 0;
        d.rn = static_cast<std::uint8_t>((insn >> 16) & 0xFu);
        d.rd = static_cast<std::uint8_t>((insn >> 12) & 0xFu);
        if ((insn & (1u << 25)) != 0) {
            d.rm = static_cast<std::uint8_t>(insn & 0xFu);
            d.shift_type = arm_shift(static_cast<std::uint8_t>((insn >> 5) & 3u));
            if ((insn & (1u << 4)) != 0) {
                d.kind = InstructionKind::Unrecognized;
                d.mnemonic = "invalid-register-offset";
                d.recognized = false;
                return d;
            }
            d.shift_amount = static_cast<std::uint8_t>((insn >> 7) & 0x1Fu);
        } else {
            d.offset = insn & 0xFFFu;
        }
        d.mnemonic = d.load ? (d.byte_transfer ? "ldrb" : "ldr")
                            : (d.byte_transfer ? "strb" : "str");
    } else if ((insn & 0x0E000000u) == 0x08000000u) {
        d = base(Isa::Arm, insn, address, 4, InstructionKind::BlockDataTransfer, "ldm/stm");
        d.condition = cond;
        d.pre_index = (insn & (1u << 24)) != 0;
        d.add_offset = (insn & (1u << 23)) != 0;
        d.writeback = (insn & (1u << 21)) != 0;
        d.load = (insn & (1u << 20)) != 0;
        d.rn = static_cast<std::uint8_t>((insn >> 16) & 0xFu);
        d.register_list = insn & 0xFFFFu;
        d.set_flags = (insn & (1u << 22)) != 0; // S bit
    } else {
        d.kind = InstructionKind::Unrecognized;
        d.mnemonic = "unrecognized";
        d.recognized = false;
    }
    return d;
}

DecodedInstruction decode_thumb(std::uint16_t first, std::uint32_t address,
                                std::optional<std::uint16_t> second) {
    DecodedInstruction d;
    d.isa = Isa::Thumb;
    d.address = address;
    d.raw = first;
    d.size = 2;

    if ((first & 0xF800u) == 0xF000u) {
        d = base(Isa::Thumb, first, address, 2,
                 InstructionKind::ThumbLongBranchPrefix, "bl-prefix");
        d.immediate = sign_extend(static_cast<std::uint32_t>(first & 0x07FFu) << 12, 23);
        if (second && ((*second & 0xF800u) == 0xF800u)) {
            const auto high = sign_extend(static_cast<std::uint32_t>(first & 0x07FFu) << 12, 23);
            const auto low = static_cast<std::int32_t>(*second & 0x07FFu) << 1;
            const auto offset = high + low;
            d = base(Isa::Thumb, (static_cast<std::uint32_t>(first) << 16) | *second,
                     address, 4, InstructionKind::ThumbLongBranchSuffix, "bl");
            d.immediate = offset;
            d.target = static_cast<std::uint32_t>(address + 4u + static_cast<std::uint32_t>(offset));
            d.flow = FlowKind::Call;
            d.rd = 14; // BL writes the return address to LR.
        }
    } else if ((first & 0xF800u) == 0xE000u) {
        d = base(Isa::Thumb, first, address, 2, InstructionKind::UnconditionalBranch, "b");
        const auto offset = sign_extend(static_cast<std::uint32_t>(first & 0x07FFu) << 1, 12);
        d.immediate = offset;
        d.target = static_cast<std::uint32_t>(address + 4u + static_cast<std::uint32_t>(offset));
        d.flow = FlowKind::DirectBranch;
    } else if ((first & 0xF000u) == 0xD000u) {
        const auto cond = static_cast<std::uint8_t>((first >> 8) & 0xFu);
        if (cond == 0xFu) {
            d = base(Isa::Thumb, first, address, 2, InstructionKind::SoftwareInterrupt, "swi");
            d.immediate = static_cast<std::int32_t>(first & 0xFFu);
            d.flow = FlowKind::SoftwareInterrupt;
        } else if (cond == 0xEu) {
            d = base(Isa::Thumb, first, address, 2, InstructionKind::Undefined, "undefined");
        } else {
            d = base(Isa::Thumb, first, address, 2, InstructionKind::ConditionalBranch, "b.cond");
            d.condition = cond;
            const auto offset = sign_extend(static_cast<std::uint32_t>(first & 0xFFu) << 1, 9);
            d.immediate = offset;
            d.target = static_cast<std::uint32_t>(address + 4u + static_cast<std::uint32_t>(offset));
            d.flow = FlowKind::ConditionalBranch;
        }
    } else if ((first & 0xE000u) == 0x0000u) {
        const auto op = static_cast<std::uint8_t>((first >> 11) & 3u);
        if (op == 3u) {
            d = base(Isa::Thumb, first, address, 2, InstructionKind::AddSubtract, "add/sub");
            d.immediate_operand = (first & (1u << 10)) != 0;
            d.opcode = static_cast<std::uint8_t>((first >> 9) & 1u);
            d.mnemonic = *d.opcode == 0u ? "add" : "sub";
            d.rn = static_cast<std::uint8_t>((first >> 3) & 7u);
            d.rd = static_cast<std::uint8_t>(first & 7u);
            if (d.immediate_operand) d.immediate_value = (first >> 6) & 7u;
            else d.rm = static_cast<std::uint8_t>((first >> 6) & 7u);
        } else {
            d = base(Isa::Thumb, first, address, 2, InstructionKind::ShiftImmediate, "lsl/lsr/asr");
            d.opcode = op;
            d.shift_type = op == 0 ? ShiftType::Lsl : (op == 1 ? ShiftType::Lsr : ShiftType::Asr);
            d.shift_amount = static_cast<std::uint8_t>((first >> 6) & 0x1Fu);
            d.rm = static_cast<std::uint8_t>((first >> 3) & 7u);
            d.rd = static_cast<std::uint8_t>(first & 7u);
        }
    } else if ((first & 0xE000u) == 0x2000u) {
        const auto op = static_cast<std::uint8_t>((first >> 11) & 3u);
        static constexpr const char* names[] = {"mov", "cmp", "add", "sub"};
        d = base(Isa::Thumb, first, address, 2,
                 InstructionKind::MoveCompareAddSubtractImmediate, names[op]);
        d.opcode = op;
        d.rd = static_cast<std::uint8_t>((first >> 8) & 7u);
        d.immediate_operand = true;
        d.immediate_value = first & 0xFFu;
        d.set_flags = op != 0;
    } else if ((first & 0xFC00u) == 0x4000u) {
        const auto op = static_cast<std::uint8_t>((first >> 6) & 0xFu);
        d = base(Isa::Thumb, first, address, 2, InstructionKind::DataProcessingRegister, kThumbAluOps[op]);
        d.opcode = op;
        d.rd = static_cast<std::uint8_t>(first & 7u);
        d.rm = static_cast<std::uint8_t>((first >> 3) & 7u);
        d.set_flags = true;
    } else if ((first & 0xFC00u) == 0x4400u) {
        const auto op = static_cast<std::uint8_t>((first >> 8) & 3u);
        const auto rd = static_cast<std::uint8_t>((first & 7u) | ((first >> 4) & 8u));
        const auto rm = static_cast<std::uint8_t>((first >> 3) & 0xFu);
        static constexpr const char* names[] = {"add", "cmp", "mov", "bx"};
        d = base(Isa::Thumb, first, address, 2, InstructionKind::HighRegisterOperation, names[op]);
        d.opcode = op;
        d.rd = rd;
        d.rm = rm;
        if (op == 3u || (op == 2u && rd == 15u)) d.flow = FlowKind::IndirectBranch;
        if (op == 1u) d.set_flags = true;
    } else if ((first & 0xF800u) == 0x4800u) {
        d = base(Isa::Thumb, first, address, 2, InstructionKind::LiteralLoad, "ldr-literal");
        d.rd = static_cast<std::uint8_t>((first >> 8) & 7u);
        d.offset = static_cast<std::uint32_t>(first & 0xFFu) << 2;
        d.target = ((address + 4u) & ~3u) + *d.offset;
        d.load = true;
    } else if ((first & 0xF000u) == 0x5000u) {
        const auto op = static_cast<std::uint8_t>((first >> 9) & 7u);
        static constexpr const char* names[] = {"str", "strh", "strb", "ldsb", "ldr", "ldrh", "ldrb", "ldsh"};
        d = base(Isa::Thumb, first, address, 2, InstructionKind::RegisterOffsetTransfer, names[op]);
        d.opcode = op;
        d.rm = static_cast<std::uint8_t>((first >> 6) & 7u);
        d.rn = static_cast<std::uint8_t>((first >> 3) & 7u);
        d.rd = static_cast<std::uint8_t>(first & 7u);
        d.load = op >= 3u;
        d.signed_transfer = op == 3u || op == 7u;
        d.byte_transfer = op == 2u || op == 3u || op == 6u;
        d.halfword_transfer = op == 1u || op == 5u || op == 7u;
    } else if ((first & 0xE000u) == 0x6000u) {
        const bool byte = (first & 0x1000u) != 0;
        const bool load = (first & 0x0800u) != 0;
        d = base(Isa::Thumb, first, address, 2, InstructionKind::ImmediateOffsetTransfer,
                 load ? (byte ? "ldrb" : "ldr") : (byte ? "strb" : "str"));
        d.load = load;
        d.byte_transfer = byte;
        d.offset = (first >> 6) & 0x1Fu;
        if (!byte) d.offset = *d.offset << 2;
        d.rn = static_cast<std::uint8_t>((first >> 3) & 7u);
        d.rd = static_cast<std::uint8_t>(first & 7u);
    } else if ((first & 0xF000u) == 0x8000u) {
        const bool load = (first & 0x0800u) != 0;
        d = base(Isa::Thumb, first, address, 2, InstructionKind::ImmediateOffsetTransfer,
                 load ? "ldrh" : "strh");
        d.load = load;
        d.offset = static_cast<std::uint32_t>((first >> 6) & 0x1Fu) << 1;
        d.halfword_transfer = true;
        d.rn = static_cast<std::uint8_t>((first >> 3) & 7u);
        d.rd = static_cast<std::uint8_t>(first & 7u);
    } else if ((first & 0xF000u) == 0x9000u) {
        const bool load = (first & 0x0800u) != 0;
        d = base(Isa::Thumb, first, address, 2, InstructionKind::StackRelativeTransfer,
                 load ? "ldr-sp" : "str-sp");
        d.load = load;
        d.offset = static_cast<std::uint32_t>(first & 0xFFu) << 2;
        d.rn = 13;
        d.rd = static_cast<std::uint8_t>((first >> 8) & 7u);
    } else if ((first & 0xF000u) == 0xA000u) {
        const bool use_sp = (first & (1u << 11)) != 0;
        d = base(Isa::Thumb, first, address, 2, InstructionKind::LoadAddress, "add-pc/sp");
        d.rn = use_sp ? 13 : 15;
        d.rd = static_cast<std::uint8_t>((first >> 8) & 7u);
        d.offset = static_cast<std::uint32_t>(first & 0xFFu) << 2;
        if (!use_sp) d.target = ((address + 4u) & ~3u) + *d.offset;
    } else if ((first & 0xFF00u) == 0xB000u) {
        d = base(Isa::Thumb, first, address, 2, InstructionKind::AdjustStackPointer, "add/sub-sp");
        d.opcode = static_cast<std::uint8_t>((first >> 7) & 1u);
        d.rn = 13;
        d.offset = static_cast<std::uint32_t>(first & 0x7Fu) << 2;
    } else if ((first & 0xFE00u) == 0xB400u || (first & 0xFE00u) == 0xBC00u) {
        const bool pop = (first & (1u << 11)) != 0;
        d = base(Isa::Thumb, first, address, 2, InstructionKind::PushPop, pop ? "pop" : "push");
        d.load = pop;
        d.register_list = first & 0xFFu;
        d.immediate_value = (first & (1u << 8)) ? 1u : 0u; // LR for PUSH / PC for POP.
        if (pop && d.immediate_value.value() != 0u) d.flow = FlowKind::IndirectBranch;
    } else if ((first & 0xF000u) == 0xC000u) {
        const bool load = (first & (1u << 11)) != 0;
        d = base(Isa::Thumb, first, address, 2, InstructionKind::MultipleTransfer,
                 load ? "ldmia" : "stmia");
        d.load = load;
        d.rn = static_cast<std::uint8_t>((first >> 8) & 7u);
        d.register_list = first & 0xFFu;
    } else {
        d.kind = InstructionKind::Unrecognized;
        d.mnemonic = "unrecognized";
        d.recognized = false;
    }
    return d;
}

std::string_view kind_name(InstructionKind kind) noexcept {
    switch (kind) {
    case InstructionKind::Branch: return "Branch";
    case InstructionKind::BranchLink: return "BranchLink";
    case InstructionKind::BranchExchange: return "BranchExchange";
    case InstructionKind::BranchLinkExchange: return "BranchLinkExchange";
    case InstructionKind::DataProcessing: return "DataProcessing";
    case InstructionKind::SingleDataTransfer: return "SingleDataTransfer";
    case InstructionKind::BlockDataTransfer: return "BlockDataTransfer";
    case InstructionKind::LongMultiply: return "LongMultiply";
    case InstructionKind::Multiply: return "Multiply";
    case InstructionKind::Swap: return "Swap";
    case InstructionKind::HalfwordTransfer: return "HalfwordTransfer";
    case InstructionKind::SoftwareInterrupt: return "SoftwareInterrupt";
    case InstructionKind::ShiftImmediate: return "ShiftImmediate";
    case InstructionKind::AddSubtract: return "AddSubtract";
    case InstructionKind::MoveCompareAddSubtractImmediate: return "MoveCompareAddSubtractImmediate";
    case InstructionKind::DataProcessingRegister: return "DataProcessingRegister";
    case InstructionKind::HighRegisterOperation: return "HighRegisterOperation";
    case InstructionKind::LiteralLoad: return "LiteralLoad";
    case InstructionKind::RegisterOffsetTransfer: return "RegisterOffsetTransfer";
    case InstructionKind::ImmediateOffsetTransfer: return "ImmediateOffsetTransfer";
    case InstructionKind::StackRelativeTransfer: return "StackRelativeTransfer";
    case InstructionKind::LoadAddress: return "LoadAddress";
    case InstructionKind::AdjustStackPointer: return "AdjustStackPointer";
    case InstructionKind::PushPop: return "PushPop";
    case InstructionKind::MultipleTransfer: return "MultipleTransfer";
    case InstructionKind::ConditionalBranch: return "ConditionalBranch";
    case InstructionKind::UnconditionalBranch: return "UnconditionalBranch";
    case InstructionKind::ThumbLongBranchPrefix: return "ThumbLongBranchPrefix";
    case InstructionKind::ThumbLongBranchSuffix: return "ThumbLongBranchSuffix";
    case InstructionKind::Undefined: return "Undefined";
    case InstructionKind::Unrecognized: return "Unrecognized";
    }
    return "Unknown";
}

std::string_view shift_name(ShiftType type) noexcept {
    switch (type) {
    case ShiftType::Lsl: return "LSL";
    case ShiftType::Lsr: return "LSR";
    case ShiftType::Asr: return "ASR";
    case ShiftType::Ror: return "ROR";
    case ShiftType::Rrx: return "RRX";
    case ShiftType::None: return "None";
    }
    return "Unknown";
}
} // namespace mq3::cpu
