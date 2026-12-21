#include "guest_cpu.hpp"

#include <bit>
#include <iomanip>
#include <optional>
#include <sstream>

namespace mq3::cpu {
namespace {
constexpr std::uint32_t kN = 1u << 31;
constexpr std::uint32_t kZ = 1u << 30;
constexpr std::uint32_t kC = 1u << 29;
constexpr std::uint32_t kV = 1u << 28;
constexpr std::uint32_t kNzcv = kN | kZ | kC | kV;

struct ShiftResult { std::uint32_t value{}; bool carry{}; bool carry_valid{}; };

void reject(InterpreterResult& out, const DecodedInstruction& d, const char* reason) {
    std::ostringstream message;
    message << "Unsupported instruction at 0x" << std::hex << d.address
            << " (" << d.mnemonic << "): " << reason;
    out.diagnostics.push_back(message.str());
    ++out.rejected_instructions;
}

bool valid_data_reg(const std::optional<std::uint8_t>& reg) {
    return reg.has_value() && *reg < 15u;
}

bool flag(const GuestState& s, std::uint32_t mask) { return (s.cpsr & mask) != 0u; }

std::int32_t sign_extend8(std::uint8_t value) {
    return (value & 0x80u) != 0u ? static_cast<std::int32_t>(value) - 0x100
                                  : static_cast<std::int32_t>(value);
}

std::int32_t sign_extend16(std::uint16_t value) {
    return (value & 0x8000u) != 0u ? static_cast<std::int32_t>(value) - 0x10000
                                   : static_cast<std::int32_t>(value);
}

std::int64_t signed_guest_value(std::uint32_t value) {
    constexpr std::int64_t kModulus = 0x1'0000'0000LL;
    return (value & kN) != 0u
        ? static_cast<std::int64_t>(value) - kModulus
        : static_cast<std::int64_t>(value);
}

void set_nz(GuestState& state, std::uint32_t value) {
    state.cpsr &= ~(kN | kZ);
    if ((value & kN) != 0u) state.cpsr |= kN;
    if (value == 0u) state.cpsr |= kZ;
}

void set_sub_flags(GuestState& state, std::uint32_t a, std::uint32_t b,
                   std::uint32_t borrow, std::uint32_t result) {
    state.cpsr &= ~kNzcv;
    if ((result & kN) != 0u) state.cpsr |= kN;
    if (result == 0u) state.cpsr |= kZ;
    const auto subtrahend = static_cast<std::uint64_t>(b) + borrow;
    if (static_cast<std::uint64_t>(a) >= subtrahend) state.cpsr |= kC;
    const auto signed_result = signed_guest_value(a) - signed_guest_value(b) - borrow;
    if (signed_result > INT32_MAX || signed_result < INT32_MIN) state.cpsr |= kV;
}

void set_add_flags(GuestState& state, std::uint32_t a, std::uint32_t b,
                   std::uint32_t carry, std::uint32_t result) {
    state.cpsr &= ~kNzcv;
    if ((result & kN) != 0u) state.cpsr |= kN;
    if (result == 0u) state.cpsr |= kZ;
    const auto wide = static_cast<std::uint64_t>(a) + b + carry;
    if ((wide >> 32u) != 0u) state.cpsr |= kC;
    const auto signed_result = signed_guest_value(a) + signed_guest_value(b) + carry;
    if (signed_result > INT32_MAX || signed_result < INT32_MIN) state.cpsr |= kV;
}

bool condition_passed(const GuestState& s, std::uint8_t cond) {
    const bool n = flag(s, kN), z = flag(s, kZ), c = flag(s, kC), v = flag(s, kV);
    switch (cond & 0xFu) {
    case 0x0: return z;                 // EQ
    case 0x1: return !z;                // NE
    case 0x2: return c;                 // CS/HS
    case 0x3: return !c;                // CC/LO
    case 0x4: return n;                 // MI
    case 0x5: return !n;                // PL
    case 0x6: return v;                 // VS
    case 0x7: return !v;                // VC
    case 0x8: return c && !z;           // HI
    case 0x9: return !c || z;           // LS
    case 0xA: return n == v;            // GE
    case 0xB: return n != v;            // LT
    case 0xC: return !z && n == v;      // GT
    case 0xD: return z || n != v;       // LE
    case 0xE: return true;              // AL
    default: return false;              // 0xF is not a normal ARM7 condition
    }
}

ShiftResult shift_operand(const DecodedInstruction& d, const GuestState& state) {
    std::uint32_t value{};
    unsigned amount{};
    bool by_register = d.shift_by_register;
    if (d.immediate_operand) {
        value = *d.immediate_value;
        amount = d.shift_amount.value_or(0u);
        if (amount == 0u) return {value, flag(state, kC), false};
        // Rotated ARM immediates are ROR(imm8, 2*rotate); the decoder
        // has already materialized the rotated value.
        return {value, (value >> 31u) != 0u, true};
    }
    value = state.r[*d.rm];
    if (by_register) amount = state.r[*d.rs] & 0xFFu;
    else amount = d.shift_amount.value_or(0u);

    const auto type = d.shift_type;
    if (by_register && amount == 0u) return {value, flag(state, kC), false};
    switch (type) {
    case ShiftType::Lsl:
        if (amount == 0u) return {value, flag(state, kC), false};
        if (amount < 32u) return {value << amount, ((value >> (32u - amount)) & 1u) != 0u, true};
        if (amount == 32u) return {0u, (value & 1u) != 0u, true};
        return {0u, false, true};
    case ShiftType::Lsr:
        if (!by_register && amount == 0u) amount = 32u;
        if (amount < 32u) return {value >> amount, ((value >> (amount - 1u)) & 1u) != 0u, true};
        if (amount == 32u) return {0u, (value >> 31u) != 0u, true};
        return {0u, false, true};
    case ShiftType::Asr:
        if (!by_register && amount == 0u) amount = 32u;
        if (amount >= 32u) {
            const bool sign = (value >> 31u) != 0u;
            return {sign ? 0xFFFFFFFFu : 0u, sign, true};
        }
        if (amount == 0u) return {value, flag(state, kC), false};
        {
            const auto shifted = static_cast<std::uint32_t>(static_cast<std::int32_t>(value) >> amount);
            return {shifted, ((value >> (amount - 1u)) & 1u) != 0u, true};
        }
    case ShiftType::Ror:
        if (!by_register && amount == 0u) return {(value >> 1u) | (flag(state, kC) ? kN : 0u), (value & 1u) != 0u, true}; // RRX
        if (amount == 0u) return {value, flag(state, kC), false};
        amount &= 31u;
        if (amount == 0u) return {value, (value >> 31u) != 0u, true};
        {
            const auto result = (value >> amount) | (value << (32u - amount));
            return {result, (result >> 31u) != 0u, true};
        }
    case ShiftType::Rrx:
        return {(value >> 1u) | (flag(state, kC) ? kN : 0u), (value & 1u) != 0u, true};
    case ShiftType::None:
    default: return {value, flag(state, kC), false};
    }
}

std::uint32_t transfer_offset(const DecodedInstruction& d, const GuestState& state,
                              bool& valid) {
    valid = true;
    if (d.rm) {
        if (*d.rm >= 15u || d.shift_by_register) { valid = false; return 0u; }
        const auto value = state.r[*d.rm];
        const auto amount = d.shift_amount.value_or(0u);
        switch (d.shift_type) {
        case ShiftType::Lsl:
            return amount >= 32u ? 0u : static_cast<std::uint32_t>(value << amount);
        case ShiftType::Lsr:
            return amount == 0u || amount >= 32u ? 0u : value >> amount;
        case ShiftType::Asr:
            if (amount == 0u || amount >= 32u) return (value & kN) ? 0xFFFFFFFFu : 0u;
            return static_cast<std::uint32_t>(static_cast<std::int32_t>(value) >> amount);
        case ShiftType::Ror:
            if (amount == 0u) return (value >> 1u) | (flag(state, kC) ? kN : 0u);
            return std::rotr(value, static_cast<int>(amount & 31u));
        case ShiftType::None:
            return value;
        case ShiftType::Rrx:
        default: valid = false; return 0u;
        }
    }
    if (!d.offset) { valid = false; return 0u; }
    return *d.offset;
}

bool execute_register_transfer(const DecodedInstruction& d, GuestState& state,
                               GuestMemory& memory, InterpreterResult& out) {
    const bool thumb_stack = d.isa == Isa::Thumb && d.kind == InstructionKind::PushPop;
    if (!d.register_list) {
        reject(out, d, "missing register list");
        return false;
    }
    auto list = *d.register_list;
    if (thumb_stack && !d.load && d.immediate_value && *d.immediate_value != 0u)
        list |= (1u << 14u); // PUSH's optional LR bit.
    if (thumb_stack && d.load && d.immediate_value && *d.immediate_value != 0u) {
        reject(out, d, "POP including PC requires interworking control-flow semantics");
        return false;
    }
    if (list == 0u) {
        reject(out, d, "empty register list is not supported");
        return false;
    }
    const bool pc_in_list = (list & 0x8000u) != 0u;
    if (pc_in_list && (d.isa != Isa::Arm || d.kind != InstructionKind::BlockDataTransfer)) {
        reject(out, d, "PC in Thumb multiple-transfer lists requires interworking semantics");
        return false;
    }

    const bool arm = d.isa == Isa::Arm && d.kind == InstructionKind::BlockDataTransfer;
    const bool thumb_multi = d.isa == Isa::Thumb && d.kind == InstructionKind::MultipleTransfer;
    if (!arm && !thumb_multi && !thumb_stack) return false;
    if (arm && d.set_flags) {
        reject(out, d, "S-bit user-bank transfer and CPSR restore are not implemented");
        return false;
    }

    const unsigned count = std::popcount(list);
    std::uint8_t base_reg = 13u;
    if (!thumb_stack) {
        if (!d.rn || *d.rn >= 15u) {
            reject(out, d, "multiple-transfer base must be r0-r14");
            return false;
        }
        base_reg = *d.rn;
    }
    const auto base = state.r[base_reg];
    const bool load = d.load;
    const bool writeback = thumb_stack || d.writeback || thumb_multi;
    if (!load && writeback && (list & (1u << base_reg)) != 0u) {
        reject(out, d, "store base register in list with writeback is unpredictable");
        return false;
    }
    if (load && writeback && (list & (1u << base_reg)) != 0u) {
        reject(out, d, "load base register in list with writeback is unpredictable");
        return false;
    }

    std::uint32_t start = base;
    std::uint32_t updated = base;
    if (thumb_stack) {
        const auto bytes = count * 4u;
        if (load) {
            start = base;
            updated = base + bytes;
        } else {
            start = base - bytes;
            updated = start;
        }
    } else if (thumb_multi) {
        start = base;
        updated = base + count * 4u;
    } else {
        // ARM LDM/STM address modes: IA, IB, DA, DB.
        const auto bytes = count * 4u;
        if (d.add_offset) {
            start = d.pre_index ? base + 4u : base;
            updated = base + bytes;
        } else {
            start = d.pre_index ? base - bytes : base - bytes + 4u;
            updated = base - bytes;
        }
    }
    const auto span = static_cast<std::uint32_t>(count * 4u);
    if (!memory.contains_range(start, span, !load)) {
        reject(out, d, load ? "multiple load crosses an unmapped guest region"
                            : "multiple store crosses an unmapped guest region");
        return false;
    }

    std::array<std::uint32_t, 16> values{};
    std::array<std::uint8_t, 16> regs{};
    unsigned index = 0;
    for (unsigned reg = 0; reg < 16u; ++reg) {
        if ((list & (1u << reg)) == 0u) continue;
        regs[index] = static_cast<std::uint8_t>(reg);
        if (!load) {
            // ARM7TDMI exposes the pipelined PC value (instruction address + 12)
            // when PC is included in an ARM STM register list.
            values[index] = reg == 15u ? d.address + 12u : state.r[reg];
        }
        ++index;
    }
    // Validate and stage every load before changing architectural state.
    if (load) {
        for (unsigned i = 0; i < count; ++i) {
            const auto loaded = memory.read32(start + i * 4u);
            if (!loaded) {
                reject(out, d, "multiple load failed while staging register values");
                return false;
            }
            values[i] = loaded.value;
        }
    } else {
        // The whole writable range was checked above; no guest state is changed
        // until all source register values have been snapshotted.
        for (unsigned i = 0; i < count; ++i) {
            if (memory.write32(start + i * 4u, values[i]) != MemoryError::None) {
                reject(out, d, "multiple store failed after range validation");
                return false;
            }
        }
    }
    if (load) {
        for (unsigned i = 0; i < count; ++i) {
            const auto reg = regs[i];
            if (reg == 15u) {
                // ARM-state LDM-to-PC aligns the target and does not perform
                // the ARMv5-style interworking behavior absent on ARM7TDMI.
                state.r[15] = values[i] & ~std::uint32_t{3u};
            } else {
                state.r[reg] = values[i];
            }
        }
    }
    if (writeback) state.r[base_reg] = updated;
    ++out.executed_instructions;
    return true;
}

InterpreterResult interpret_impl(std::span<const DecodedInstruction> block,
                                  GuestState& state, GuestMemory* memory) {
    InterpreterResult out;
    for (const auto& d : block) {
        const bool arm_single = d.isa == Isa::Arm && d.kind == InstructionKind::SingleDataTransfer;
        const bool arm_half = d.isa == Isa::Arm && d.kind == InstructionKind::HalfwordTransfer;
        const bool thumb_transfer = d.isa == Isa::Thumb &&
            (d.kind == InstructionKind::RegisterOffsetTransfer ||
             d.kind == InstructionKind::ImmediateOffsetTransfer ||
             d.kind == InstructionKind::StackRelativeTransfer);
        const bool multiple_transfer = d.isa == Isa::Arm && d.kind == InstructionKind::BlockDataTransfer;
        const bool thumb_multiple = d.isa == Isa::Thumb &&
            (d.kind == InstructionKind::MultipleTransfer || d.kind == InstructionKind::PushPop);
        if (d.recognized && (multiple_transfer || thumb_multiple)) {
            if (d.isa == Isa::Arm && d.condition == 0xFu) {
                reject(out, d, "condition 0xF is not implemented on ARM7TDMI"); continue;
            }
            if (d.isa == Isa::Arm && !condition_passed(state, d.condition)) {
                ++out.skipped_instructions; continue;
            }
            if (!memory) { reject(out, d, "multiple transfer requires GuestMemory"); continue; }
            execute_register_transfer(d, state, *memory, out);
            continue;
        }
        if (d.recognized && (arm_single || arm_half || thumb_transfer)) {
            if (d.isa == Isa::Arm && d.condition == 0xFu) {
                reject(out, d, "condition 0xF is not implemented on ARM7TDMI"); continue;
            }
            if (d.isa == Isa::Arm && !condition_passed(state, d.condition)) {
                ++out.skipped_instructions; continue;
            }
            if (!memory) { reject(out, d, "memory transfer requires GuestMemory"); continue; }
            if (!d.rn || !d.rd || *d.rn >= 15u || *d.rd > 15u) {
                reject(out, d, "base must be r0-r14 and transfer register must be r0-r15"); continue;
            }
            const bool pc_transfer = *d.rd == 15u;
            if (pc_transfer && (d.isa != Isa::Arm || d.signed_transfer ||
                                d.halfword_transfer || d.byte_transfer)) {
                reject(out, d, "PC transfer is supported only for ARM word LDR/STR"); continue;
            }
            if (d.writeback && !pc_transfer && *d.rn == *d.rd) {
                reject(out, d, "base/destination overlap with writeback is unpredictable"); continue;
            }
            if (d.signed_transfer && !d.load) {
                reject(out, d, "signed store encoding is invalid"); continue;
            }
            bool offset_valid = false;
            const auto offset = transfer_offset(d, state, offset_valid);
            if (!offset_valid) { reject(out, d, "unsupported or malformed address offset"); continue; }
            const auto base = state.r[*d.rn];
            const auto adjusted = d.add_offset ? base + offset : base - offset;
            const auto address = d.pre_index ? adjusted : base;

            if (d.load) {
                if (d.signed_transfer && d.byte_transfer) {
                    const auto loaded = memory->read8(address);
                    if (!loaded) { reject(out, d, "signed-byte load from unmapped guest address"); continue; }
                    state.r[*d.rd] = static_cast<std::uint32_t>(sign_extend8(loaded.value));
                } else if (d.signed_transfer && d.halfword_transfer && (address & 1u) != 0u) {
                    // ARM7TDMI LDRSH at an odd address behaves as a signed-byte load.
                    const auto loaded = memory->read8(address);
                    if (!loaded) { reject(out, d, "odd-address LDRSH from unmapped guest address"); continue; }
                    state.r[*d.rd] = static_cast<std::uint32_t>(sign_extend8(loaded.value));
                } else if (d.halfword_transfer) {
                    const auto loaded = memory->read16(address);
                    if (!loaded) { reject(out, d, "halfword load from unmapped guest address"); continue; }
                    if (d.signed_transfer) {
                        state.r[*d.rd] = static_cast<std::uint32_t>(sign_extend16(loaded.value));
                    } else state.r[*d.rd] = loaded.value;
                } else if (d.byte_transfer) {
                    const auto loaded = memory->read8(address);
                    if (!loaded) { reject(out, d, "byte load from unmapped guest address"); continue; }
                    state.r[*d.rd] = loaded.value;
                } else {
                    const auto loaded = memory->read32(address);
                    if (!loaded) { reject(out, d, "word load crosses an unmapped guest region"); continue; }
                    state.r[*d.rd] = pc_transfer
                        ? (loaded.value & ~std::uint32_t{3u})
                        : loaded.value;
                }
            } else {
                const auto value = pc_transfer ? d.address + 12u : state.r[*d.rd];
                MemoryError error = MemoryError::None;
                if (d.halfword_transfer) error = memory->write16(address, static_cast<std::uint16_t>(value));
                else if (d.byte_transfer) error = memory->write8(address, static_cast<std::uint8_t>(value));
                else error = memory->write32(address, value);
                if (error != MemoryError::None) { reject(out, d, "store to unmapped guest address"); continue; }
            }
            if (d.writeback) state.r[*d.rn] = adjusted;
            ++out.executed_instructions;
            continue;
        }
        if (d.recognized && d.isa == Isa::Arm && d.kind == InstructionKind::Multiply) {
            if (d.condition >= 15u || !valid_data_reg(d.rd) || !valid_data_reg(d.rm) ||
                !valid_data_reg(d.rs) || d.rd == d.rm ||
                (d.accumulate && !valid_data_reg(d.rn))) {
                reject(out, d, "Invalid ARM multiply registers or condition");
                continue;
            }
            if (!condition_passed(state, d.condition)) { ++out.skipped_instructions; continue; }
            auto result = state.r[*d.rm] * state.r[*d.rs];
            if (d.accumulate) result += state.r[*d.rn];
            state.r[*d.rd] = result;
            if (d.set_flags) set_nz(state, result);
            ++out.executed_instructions;
            continue;
        }
        if (d.recognized && d.isa == Isa::Arm && d.kind == InstructionKind::LongMultiply) {
            if (d.condition >= 15u || !valid_data_reg(d.rd) || !valid_data_reg(d.rn) ||
                !valid_data_reg(d.rm) || !valid_data_reg(d.rs) ||
                d.rd == d.rn || d.rd == d.rm || d.rn == d.rm) {
                reject(out, d, "Invalid ARM long-multiply registers or condition");
                continue;
            }
            if (!condition_passed(state, d.condition)) { ++out.skipped_instructions; continue; }
            const auto a = state.r[*d.rm];
            const auto b = state.r[*d.rs];
            auto result = (d.raw & (1u << 22u))
                ? static_cast<std::uint64_t>(std::int64_t(static_cast<std::int32_t>(a)) *
                                             static_cast<std::int32_t>(b))
                : std::uint64_t(a) * b;
            if (d.accumulate) result += (std::uint64_t(state.r[*d.rn]) << 32u) | state.r[*d.rd];
            state.r[*d.rd] = static_cast<std::uint32_t>(result);
            state.r[*d.rn] = static_cast<std::uint32_t>(result >> 32u);
            if (d.set_flags)
                state.cpsr = (state.cpsr & 0x3FFFFFFFu) | (state.r[*d.rn] & 0x80000000u) |
                             (result == 0u ? 0x40000000u : 0u);
            ++out.executed_instructions;
            continue;
        }
        if (!d.recognized || d.isa != Isa::Arm || d.kind != InstructionKind::DataProcessing) {
            reject(out, d, "only recognized ARM data-processing instructions are supported");
            continue;
        }
        if (d.condition == 0xFu) {
            reject(out, d, "condition 0xF is not implemented on ARM7TDMI");
            continue;
        }
        if (!condition_passed(state, d.condition)) { ++out.skipped_instructions; continue; }
        if (!d.opcode) { reject(out, d, "missing data-processing opcode"); continue; }
        const auto op = *d.opcode;
        const bool test_op = op >= 8u && op <= 11u;
        if (op > 15u) {
            reject(out, d, "data-processing opcode is not implemented"); continue;
        }
        if ((!test_op && !valid_data_reg(d.rd)) || (test_op && d.rd.has_value())) {
            reject(out, d, "invalid destination register for operation"); continue;
        }
        if (d.shift_by_register && (!d.rs || *d.rs >= 15u)) {
            reject(out, d, "register-specified shift requires Rs in r0-r14"); continue;
        }
        if (!d.immediate_operand && !valid_data_reg(d.rm)) {
            reject(out, d, "second operand must be r0-r14"); continue;
        }
        if (op != 13u && op != 15u && !valid_data_reg(d.rn)) {
            reject(out, d, "first operand must be r0-r14"); continue;
        }
        if (d.immediate_operand && !d.immediate_value) {
            reject(out, d, "missing immediate operand"); continue;
        }

        const auto shifted = shift_operand(d, state);
        const std::uint32_t rhs = shifted.value;
        const std::uint32_t lhs = (op == 13u || op == 15u) ? 0u : state.r[*d.rn];
        const std::uint32_t carry_in = flag(state, kC) ? 1u : 0u;
        const std::uint32_t borrow_in = 1u - carry_in;
        std::uint32_t value{};
        bool arithmetic_add = false;
        bool arithmetic_sub = false;
        std::uint32_t arithmetic_carry = 0u;
        switch (op) {
        case 0u: case 8u: value = lhs & rhs; break;
        case 1u: case 9u: value = lhs ^ rhs; break;
        case 2u: case 10u: value = lhs - rhs; arithmetic_sub = true; break;
        case 3u: value = rhs - lhs; arithmetic_sub = true; break;
        case 4u: case 11u: value = lhs + rhs; arithmetic_add = true; break;
        case 5u:
            value = lhs + rhs + carry_in; arithmetic_add = true;
            arithmetic_carry = carry_in; break;
        case 6u:
            value = lhs - rhs - borrow_in; arithmetic_sub = true;
            arithmetic_carry = borrow_in; break;
        case 7u:
            value = rhs - lhs - borrow_in; arithmetic_sub = true;
            arithmetic_carry = borrow_in; break;
        case 12u: value = lhs | rhs; break;
        case 13u: value = rhs; break;
        case 14u: value = lhs & ~rhs; break;
        case 15u: value = ~rhs; break;
        default: break;
        }
        if (!test_op) state.r[*d.rd] = value;
        if (d.set_flags) {
            if (arithmetic_sub) {
                const auto minuend = (op == 3u || op == 7u) ? rhs : lhs;
                const auto subtrahend = (op == 3u || op == 7u) ? lhs : rhs;
                set_sub_flags(state, minuend, subtrahend, arithmetic_carry, value);
            } else if (arithmetic_add) {
                set_add_flags(state, lhs, rhs, arithmetic_carry, value);
            } else {
                set_nz(state, value);
                if (shifted.carry_valid) {
                    state.cpsr &= ~kC;
                    if (shifted.carry) state.cpsr |= kC;
                }
            }
        }
        ++out.executed_instructions;
    }
    return out;
}
} // namespace

InterpreterResult interpret_arm_block(const std::vector<DecodedInstruction>& block,
                                      GuestState& state) {
    return interpret_impl(block, state, nullptr);
}

InterpreterResult interpret_arm_block(const std::vector<DecodedInstruction>& block,
                                      GuestState& state, GuestMemory& memory) {
    return interpret_impl(block, state, &memory);
}

InterpreterResult interpret_arm_instruction(const DecodedInstruction& instruction,
                                            GuestState& state, GuestMemory& memory) {
    return interpret_impl(std::span<const DecodedInstruction>(&instruction, 1), state, &memory);
}

} // namespace mq3::cpu
