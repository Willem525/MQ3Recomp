#include "x64_translator.hpp"

#include "x64_emitter.hpp"

#include <array>
#include <sstream>

namespace mq3::x64 {
namespace {
constexpr std::array<Gpr, 8> kGuestMap{
    Gpr::R8, Gpr::R9, Gpr::R10, Gpr::R11,
    Gpr::R12, Gpr::R13, Gpr::R14, Gpr::R15
};

bool valid_guest_reg(const std::optional<std::uint8_t>& reg) {
    return reg.has_value() && *reg < kGuestMap.size();
}

void reject(TranslationResult& out, const ir::Instruction& insn, const char* why) {
    std::ostringstream message;
    message << "Unsupported instruction at 0x" << std::hex << insn.source.address
            << " (" << insn.source.mnemonic << "): " << why;
    out.diagnostics.push_back(message.str());
    ++out.rejected_instructions;
}
void append_conditional(std::vector<std::uint8_t>& output, unsigned condition, const std::vector<std::uint8_t>& bytes) {
        // Index a 16-bit truth table by the current CPSR NZCV nibble.
        if (condition != 14) {
            unsigned mask = 0;
            for (unsigned f=0; f<16; ++f) {
                bool n=f&8, z=f&4, c=f&2, v=f&1;
                const bool pass[]{z,!z,c,!c,n,!n,v,!v,c&&!z,!c||z,n==v,n!=v,!z&&n==v,z||n!=v};
                if (pass[condition]) mask |= 1u<<f;
            }
            // MOV EAX,[RCX+64]; SHR EAX,28; MOV EDX,mask; BT EDX,EAX; JNC rel32
            output.insert(output.end(), {0x8B,0x41,0x40,0xC1,0xE8,0x1C,0xBA,
                static_cast<std::uint8_t>(mask),static_cast<std::uint8_t>(mask>>8),0,0,0x0F,0xA3,0xC2,0x0F,0x83});
            auto len=static_cast<std::uint32_t>(bytes.size());
            for(unsigned i=0;i<4;++i) output.push_back(static_cast<std::uint8_t>(len>>(8*i)));
        }
        output.insert(output.end(),bytes.begin(),bytes.end());
}

}

TranslationResult translate_block(const ir::BasicBlock& block) {
    TranslationResult out;
    CodeBuffer code;
    std::vector<std::uint8_t> output;

    for (const auto& insn : block.instructions) {
        code.clear();
        const auto& d = insn.source;
        const bool bx = d.kind == cpu::InstructionKind::BranchExchange ||
            (d.isa == cpu::Isa::Thumb && d.kind == cpu::InstructionKind::HighRegisterOperation && d.opcode == 3);
        if (bx) {
            if (!d.recognized || !d.rm || *d.rm >= 15 || d.condition > 14 ||
                &insn != &block.instructions.back() || (d.isa == cpu::Isa::Thumb && (d.raw & 0x87u))) {
                reject(out, insn, "unsupported BX"); continue;
            }
            // Default fallthrough; taken path loads target from live guest register.
            output.insert(output.end(), {0xC7,0x41,0x3C});
            auto next = d.address + d.size;
            for(unsigned j=0;j<4;++j) output.push_back(static_cast<std::uint8_t>(next>>(8*j)));
            std::vector<std::uint8_t> taken;
            if (*d.rm < 8) taken.insert(taken.end(), {0x44,0x89,static_cast<std::uint8_t>(0xC0 | (*d.rm<<3))});
            else taken.insert(taken.end(), {0x8B,0x41,static_cast<std::uint8_t>(*d.rm*4)});
            // EAX=target; clear T, then set T and align according to target bit 0.
            taken.insert(taken.end(), {0x83,0x61,0x40,0xDF,0xA8,0x01,0x74,0x09,
                0x83,0x49,0x40,0x20,0x83,0xE0,0xFE,0xEB,0x03,0x83,0xE0,0xFC,0x89,0x41,0x3C});
            append_conditional(output,d.condition,taken);
            ++out.translated_instructions; continue;
        }
        if (d.isa == cpu::Isa::Thumb && (d.kind == cpu::InstructionKind::ConditionalBranch || d.kind == cpu::InstructionKind::UnconditionalBranch)) {
            if (!d.recognized || !d.target || d.condition > 14 || &insn != &block.instructions.back()) {
                reject(out, insn, "unsupported Thumb branch"); continue;
            }
            auto store_pc = [](std::vector<std::uint8_t>& bytes, std::uint32_t value) {
                bytes.insert(bytes.end(), {0xC7,0x41,0x3C});
                for(unsigned j=0;j<4;++j) bytes.push_back(static_cast<std::uint8_t>(value>>(8*j)));
            };
            store_pc(output,d.address+2); std::vector<std::uint8_t> taken; store_pc(taken,*d.target);
            append_conditional(output,d.condition,taken); ++out.translated_instructions; continue;
        }
        if (d.isa == cpu::Isa::Thumb && d.recognized &&
            d.kind == cpu::InstructionKind::AdjustStackPointer && d.offset && d.opcode) {
            code.load_guest_r32(Gpr::Rax, 13u);
            if (*d.opcode == 0u) code.add_r32_imm32(Gpr::Rax, *d.offset);
            else code.sub_r32_imm32(Gpr::Rax, *d.offset);
            code.store_guest_r32(13u, Gpr::Rax);
            output.insert(output.end(), code.bytes().begin(), code.bytes().end());
            ++out.translated_instructions;
            continue;
        }
        if (d.isa == cpu::Isa::Thumb && d.recognized &&
            d.kind == cpu::InstructionKind::LoadAddress && valid_guest_reg(d.rd) && d.offset) {
            const auto destination = kGuestMap[*d.rd];
            if (d.rn == 13u) {
                code.load_guest_r32(destination, 13u);
                code.add_r32_imm32(destination, *d.offset);
            } else {
                code.mov_r32_imm32(destination, ((d.address + 4u) & ~3u) + *d.offset);
            }
            output.insert(output.end(), code.bytes().begin(), code.bytes().end());
            ++out.translated_instructions;
            continue;
        }
        if (d.isa == cpu::Isa::Thumb && d.recognized &&
            d.kind == cpu::InstructionKind::HighRegisterOperation &&
            d.opcode == 2u && d.rd && *d.rd <= 15u && d.rm && *d.rm <= 15u) {
            if (*d.rd == 15u && &insn != &block.instructions.back()) {
                reject(out, insn, "nonterminal Thumb MOV to PC");
                continue;
            }
            const auto destination = *d.rd < 8u ? kGuestMap[*d.rd] : Gpr::Rax;
            if (*d.rm < 8u) code.mov_r32_r32(destination, kGuestMap[*d.rm]);
            else if (*d.rm == 15u) code.mov_r32_imm32(destination, d.address + 4u);
            else code.load_guest_r32(destination, *d.rm);
            output.insert(output.end(), code.bytes().begin(), code.bytes().end());
            if (*d.rd == 15u) output.insert(output.end(), {0x83, 0xE0, 0xFE}); // AND EAX,-2
            code.clear();
            if (*d.rd >= 8u) code.store_guest_r32(*d.rd, destination);
            output.insert(output.end(), code.bytes().begin(), code.bytes().end());
            ++out.translated_instructions;
            continue;
        }
        if (d.isa == cpu::Isa::Thumb && d.recognized &&
            d.kind == cpu::InstructionKind::HighRegisterOperation &&
            d.opcode && *d.opcode <= 1u && d.rd && *d.rd < 15u && d.rm && *d.rm <= 15u) {
            const bool compare_high = *d.opcode == 1u;
            const auto destination = !compare_high && *d.rd < 8u ? kGuestMap[*d.rd] : Gpr::Rax;
            if (*d.rd >= 8u) code.load_guest_r32(destination, *d.rd);
            else if (compare_high) code.mov_r32_r32(destination, kGuestMap[*d.rd]);
            auto source = Gpr::Rdx;
            if (*d.rm < 8u) source = kGuestMap[*d.rm];
            else if (*d.rm == 15u) code.mov_r32_imm32(source, d.address + 4u);
            else code.load_guest_r32(source, *d.rm);
            if (compare_high) {
                code.sub_r32_r32(destination, source);
                code.capture_arithmetic_nzcv(true);
            } else {
                code.add_r32_r32(destination, source);
                if (*d.rd >= 8u) code.store_guest_r32(*d.rd, destination);
            }
            output.insert(output.end(), code.bytes().begin(), code.bytes().end());
            ++out.translated_instructions;
            continue;
        }
        if (d.isa == cpu::Isa::Thumb && d.kind == cpu::InstructionKind::DataProcessingRegister &&
            d.opcode && *d.opcode >= 9u && *d.opcode <= 11u) {
            if (!d.recognized || !valid_guest_reg(d.rd) || !valid_guest_reg(d.rm)) {
                reject(out, insn, "invalid Thumb arithmetic operands");
                continue;
            }
            const auto rd = kGuestMap[*d.rd];
            const auto rm = kGuestMap[*d.rm];
            const bool negate = *d.opcode == 9u;
            const bool add = *d.opcode == 11u;
            if (negate) code.mov_r32_imm32(Gpr::Rax, 0u);
            else code.mov_r32_r32(Gpr::Rax, rd);
            if (add) code.add_r32_r32(Gpr::Rax, rm);
            else code.sub_r32_r32(Gpr::Rax, rm);
            if (negate) code.mov_r32_r32(rd, Gpr::Rax);
            code.capture_arithmetic_nzcv(!add);
            output.insert(output.end(), code.bytes().begin(), code.bytes().end());
            ++out.translated_instructions;
            continue;
        }
        if (d.isa == cpu::Isa::Thumb && d.kind == cpu::InstructionKind::DataProcessingRegister &&
            d.opcode && (*d.opcode == 0u || *d.opcode == 1u || *d.opcode == 8u || *d.opcode == 12u || *d.opcode == 13u || *d.opcode == 14u || *d.opcode == 15u)) {
            if (!d.recognized || !valid_guest_reg(d.rd) || !valid_guest_reg(d.rm)) {
                reject(out, insn, "invalid Thumb logical operands");
                continue;
            }
            const auto rd = kGuestMap[*d.rd];
            const auto rm = kGuestMap[*d.rm];
            auto result = rd;
            switch (*d.opcode) {
            case 0u: code.and_r32_r32(rd, rm); break;
            case 1u: code.xor_r32_r32(rd, rm); break;
            case 8u:
                result = Gpr::Rax;
                code.mov_r32_r32(result, rd);
                code.and_r32_r32(result, rm);
                break;
            case 12u: code.or_r32_r32(rd, rm); break;
            case 13u: code.mul_r32_r32(rd, rm); break;
            case 14u:
                code.mov_r32_imm32(Gpr::Rdx, 0xFFFFFFFFu);
                code.xor_r32_r32(Gpr::Rdx, rm);
                code.and_r32_r32(rd, Gpr::Rdx);
                break;
            case 15u:
                code.mov_r32_imm32(Gpr::Rdx, 0xFFFFFFFFu);
                code.xor_r32_r32(Gpr::Rdx, rm);
                code.mov_r32_r32(rd, Gpr::Rdx);
                break;
            }
            code.capture_logical_nz(result, false, false);
            output.insert(output.end(), code.bytes().begin(), code.bytes().end());
            ++out.translated_instructions;
            continue;
        }
        if (d.isa == cpu::Isa::Thumb && d.kind == cpu::InstructionKind::ShiftImmediate) {
            if (!d.recognized || !valid_guest_reg(d.rd) || !valid_guest_reg(d.rm) ||
                !d.opcode || *d.opcode > 2u || !d.shift_amount || *d.shift_amount > 31u) {
                reject(out, insn, "invalid Thumb immediate shift");
                continue;
            }
            constexpr std::array shifts{Shift::Left, Shift::LogicalRight, Shift::ArithmeticRight};
            const auto amount = *d.shift_amount == 0u && *d.opcode != 0u ? 32u : *d.shift_amount;
            const auto destination = kGuestMap[*d.rd];
            if (d.rd != d.rm) code.mov_r32_r32(destination, kGuestMap[*d.rm]);
            code.shift_guest_r32(destination, shifts[*d.opcode], amount);
            code.capture_logical_nz(destination, false, false);
            output.insert(output.end(), code.bytes().begin(), code.bytes().end());
            ++out.translated_instructions;
            continue;
        }
        if (d.isa == cpu::Isa::Thumb && d.kind == cpu::InstructionKind::AddSubtract) {
            if (!d.recognized || !d.rd || *d.rd >= 8u || !d.rn || *d.rn >= 8u ||
                !d.opcode || *d.opcode > 1u ||
                (d.immediate_operand ? (!d.immediate_value || *d.immediate_value > 7u)
                                     : (!d.rm || *d.rm >= 8u))) {
                reject(out, insn, "invalid Thumb ADD/SUB");
                continue;
            }
            const auto arm_opcode = *d.opcode == 0u ? 4u : 2u;
            const auto operand = d.immediate_operand ? (1u << 25u) | *d.immediate_value : *d.rm;
            const auto raw = 0xE0100000u | (arm_opcode << 21u) | (*d.rn << 16u) |
                             (*d.rd << 12u) | operand;
            ir::BasicBlock one;
            one.instructions.push_back(ir::lower(cpu::decode_arm(raw, d.address)));
            const auto translated = translate_block(one);
            if (translated.rejected_instructions) {
                reject(out, insn, "Thumb ADD/SUB lowering failed");
                continue;
            }
            output.insert(output.end(), translated.code.begin(), translated.code.end());
            ++out.translated_instructions;
            continue;
        }
        if (d.isa == cpu::Isa::Thumb && d.kind == cpu::InstructionKind::MoveCompareAddSubtractImmediate) {
            if (!d.recognized || !d.rd || *d.rd>=8 || !d.opcode || *d.opcode>3 || !d.immediate_value || *d.immediate_value>255) {
                reject(out, insn, "invalid Thumb immediate"); continue;
            }
            // Reuse ARM arithmetic lowering; MOVS preserves C/V and updates N/Z separately.
            if (*d.opcode != 0) {
                const unsigned op = *d.opcode==1?10:*d.opcode==2?4:2;
                auto raw=0xE2100000u | (op<<21) | (*d.rd<<16) | ((*d.opcode==1?0u:*d.rd)<<12) | *d.immediate_value;
                ir::BasicBlock one; one.instructions.push_back(ir::lower(cpu::decode_arm(raw,d.address)));
                auto t=translate_block(one); if(t.rejected_instructions) { reject(out,insn,"Thumb arithmetic lowering failed"); continue; }
                output.insert(output.end(),t.code.begin(),t.code.end());
            } else {
                code.mov_r32_imm32(kGuestMap[*d.rd],*d.immediate_value);
                output.insert(output.end(),code.bytes().begin(),code.bytes().end());
                output.insert(output.end(),{0x81,0x61,0x40,0xFF,0xFF,0xFF,0x3F});
                if (*d.immediate_value==0) output.insert(output.end(),{0x81,0x49,0x40,0,0,0,0x40});
            }
            ++out.translated_instructions; continue;
        }
        if (d.isa == cpu::Isa::Arm && (d.kind == cpu::InstructionKind::Branch || d.kind == cpu::InstructionKind::BranchLink)) {
            if (!d.recognized || !d.target || d.condition > 14 || (&insn != &block.instructions.back())) {
                reject(out, insn, "invalid or nonterminal branch"); continue;
            }
            auto store = [](std::vector<std::uint8_t>& bytes, unsigned reg, std::uint32_t value) {
                bytes.insert(bytes.end(), {0xC7,0x41,static_cast<std::uint8_t>(reg*4)});
                for(unsigned i=0;i<4;++i) bytes.push_back(static_cast<std::uint8_t>(value>>(8*i)));
            };
            store(output,15,d.address+4u);
            std::vector<std::uint8_t> taken;
            if(d.kind == cpu::InstructionKind::BranchLink) store(taken,14,d.address+4u);
            store(taken,15,*d.target);
            append_conditional(output,d.condition,taken);
            ++out.translated_instructions; continue;
        }
        // ARM flag-neutral ADD immediate with architectural PC as operand,
        // and MOV LR,PC (used by ARM-to-Thumb startup veneers).
        if (d.isa == cpu::Isa::Arm && d.recognized && d.kind == cpu::InstructionKind::DataProcessing && d.condition <= 14 && !d.set_flags && d.opcode) {
            if (*d.opcode == 4 && d.rn == 15 && (valid_guest_reg(d.rd) || d.rd == 14u) && d.immediate_operand && d.immediate_value) {
                const auto destination = d.rd == 14u ? Gpr::Rax : kGuestMap[*d.rd];
                code.mov_r32_imm32(destination, d.address + 8u + *d.immediate_value);
                if (d.rd == 14u) code.store_guest_r32(14u, destination);
                append_conditional(output,d.condition,code.bytes()); ++out.translated_instructions; continue;
            }
            if (*d.opcode == 13 && d.rd == 14 && d.rm == 15 && !d.immediate_operand && !d.shift_by_register && d.shift_type == cpu::ShiftType::Lsl && d.shift_amount == 0) {
                std::vector<std::uint8_t> bytes{0xC7,0x41,56};
                auto value=d.address+8u;
                for(unsigned j=0;j<4;++j) bytes.push_back(static_cast<std::uint8_t>(value>>(8*j)));
                append_conditional(output,d.condition,bytes); ++out.translated_instructions; continue;
            }
        }
        const bool compare = d.isa == cpu::Isa::Arm && d.opcode && (*d.opcode >= 8 && *d.opcode <= 11) && d.kind == cpu::InstructionKind::DataProcessing && d.set_flags;
        const bool logical = d.isa == cpu::Isa::Arm && d.kind == cpu::InstructionKind::DataProcessing && d.opcode && (*d.opcode == 0 || *d.opcode == 1 || *d.opcode == 8 || *d.opcode == 9 || *d.opcode == 12 || *d.opcode == 13);
        if (!d.recognized || insn.op != ir::Op::IntegerAlu) {
            reject(out, insn, "only recognized integer ALU operations are supported");
            continue;
        }
        if (d.condition > 0xEu || (d.isa != cpu::Isa::Arm && d.condition != 0xEu)) {
            reject(out, insn, "invalid or unsupported condition");
            continue;
        }
        if (d.set_flags && !logical && !(d.isa == cpu::Isa::Arm && d.kind == cpu::InstructionKind::DataProcessing && d.opcode && (*d.opcode == 2u || *d.opcode == 4u || compare))) {
            reject(out, insn, "only ARM ADDS, SUBS, CMP and CMN flag updates are implemented");
            continue;
        }
        if (!compare && !valid_guest_reg(d.rd)) {
            reject(out, insn, "destination must be guest r0-r7");
            continue;
        }
        const auto dst = compare ? Gpr::Rax : kGuestMap[*d.rd];
        const bool is_arm_dp = d.isa == cpu::Isa::Arm &&
                               d.kind == cpu::InstructionKind::DataProcessing;
        const bool is_thumb_imm = d.isa == cpu::Isa::Thumb &&
            d.kind == cpu::InstructionKind::MoveCompareAddSubtractImmediate;
        const bool is_thumb_high = d.isa == cpu::Isa::Thumb &&
            d.kind == cpu::InstructionKind::HighRegisterOperation;
        const bool is_thumb_alu = d.isa == cpu::Isa::Thumb &&
            d.kind == cpu::InstructionKind::DataProcessingRegister;

        if (is_arm_dp) {
            if (!d.opcode || d.shift_by_register ||
                (!d.immediate_operand && d.shift_type != cpu::ShiftType::None &&
                 (d.shift_type != cpu::ShiftType::Lsl || !d.shift_amount || *d.shift_amount != 0))) {
                reject(out, insn, "ARM operand2 shift is outside the supported subset");
                continue;
            }
            const auto op = compare ? (*d.opcode == 8 ? 0u : *d.opcode == 9 ? 1u : *d.opcode == 10 ? 2u : 4u) : *d.opcode;
            if (op != 0u && op != 1u && op != 2u && op != 4u &&
                op != 12u && op != 13u) {
                reject(out, insn, "ARM data-processing opcode is not implemented");
                continue;
            }
            if (op != 13u && !valid_guest_reg(d.rn) && !(logical && compare && d.rn && *d.rn < 16)) {
                reject(out, insn, "first operand must be guest r0-r7");
                continue;
            }
            auto load_lhs = [&] {
                if (*d.rn < 8) code.mov_r32_r32(dst,kGuestMap[*d.rn]);
                else if (*d.rn == 15) code.mov_r32_imm32(dst,d.address+8u);
                else code.load_guest_r32(dst,*d.rn);
            };
            if (d.immediate_operand) {
                if (!d.immediate_value) { reject(out, insn, "missing immediate operand"); continue; }
                if (op == 13u) code.mov_r32_imm32(dst, *d.immediate_value);
                else if (op == 4u) {
                    load_lhs();
                    code.add_r32_imm32(dst, *d.immediate_value);
                } else if (op == 2u) {
                    load_lhs();
                    code.sub_r32_imm32(dst, *d.immediate_value);
                } else {
                    code.mov_r32_imm32(Gpr::Rdx, *d.immediate_value);
                    load_lhs();
                    if (op == 0) code.and_r32_r32(dst,Gpr::Rdx);
                    else if (op == 1) code.xor_r32_r32(dst,Gpr::Rdx);
                    else code.or_r32_r32(dst,Gpr::Rdx);
                }
            } else {
                if (!valid_guest_reg(d.rm)) { reject(out, insn, "second operand must be guest r0-r7"); continue; }
                auto src2 = kGuestMap[*d.rm];
                if (op == 13u) code.mov_r32_r32(dst, src2);
                else {
                    if (!compare && *d.rn != *d.rd && *d.rm == *d.rd) {
                        code.mov_r32_r32(Gpr::Rax, src2);
                        src2 = Gpr::Rax;
                    }
                    if (compare || *d.rn != *d.rd) load_lhs();
                    if (op == 0u) code.and_r32_r32(dst, src2);
                    else if (op == 1u) code.xor_r32_r32(dst, src2);
                    else if (op == 2u) code.sub_r32_r32(dst, src2);
                    else if (op == 4u) code.add_r32_r32(dst, src2);
                    else if (op == 12u) code.or_r32_r32(dst, src2);
                }
            }
        } else if (is_thumb_imm) {
            if (!d.opcode || !d.immediate_value || (*d.opcode != 0u && *d.opcode != 2u && *d.opcode != 3u)) {
                reject(out, insn, "only flag-neutral Thumb MOV/ADD/SUB immediates are accepted");
                continue;
            }
            // Thumb MOV/ADD/SUB immediate encodings update flags. This backend
            // deliberately refuses them until CPSR emulation exists.
            reject(out, insn, "Thumb immediate ALU encoding updates flags");
            continue;
        } else if (is_thumb_high || is_thumb_alu) {
            reject(out, insn, "Thumb register ALU flag semantics are not implemented");
            continue;
        } else {
            reject(out, insn, "instruction family is not implemented");
            continue;
        }
        if (d.set_flags && logical) {
            code.capture_logical_nz(dst, d.immediate_operand && d.shift_amount.value_or(0) != 0,
                                    d.immediate_value.value_or(0) >> 31);
        } else if (d.set_flags) code.capture_arithmetic_nzcv(*d.opcode == 2u || *d.opcode == 10u);
        append_conditional(output, d.condition, code.bytes());
        ++out.translated_instructions;
    }

    out.code = std::move(output);
    return out;
}

} // namespace mq3::x64
