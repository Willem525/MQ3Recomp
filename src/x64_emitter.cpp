#include "x64_emitter.hpp"

#include <utility>
#include <initializer_list>

namespace mq3::x64 {
namespace {
constexpr std::uint8_t reg_code(Gpr reg) noexcept {
    return static_cast<std::uint8_t>(reg);
}
}

void CodeBuffer::emit_rex(bool r, bool x, bool b) {
    const auto rex = static_cast<std::uint8_t>(0x40u | (r ? 0x04u : 0u) |
                                               (x ? 0x02u : 0u) | (b ? 0x01u : 0u));
    if (rex != 0x40u) bytes_.push_back(rex);
}

void CodeBuffer::emit_modrm(std::uint8_t mod, std::uint8_t reg, std::uint8_t rm) {
    bytes_.push_back(static_cast<std::uint8_t>(((mod & 3u) << 6u) |
                                               ((reg & 7u) << 3u) | (rm & 7u)));
}

void CodeBuffer::mov_r32_imm32(Gpr destination, std::uint32_t immediate) {
    const auto dst = reg_code(destination);
    emit_rex(false, false, (dst & 8u) != 0);
    bytes_.push_back(static_cast<std::uint8_t>(0xB8u + (dst & 7u)));
    for (unsigned shift = 0; shift < 32; shift += 8)
        bytes_.push_back(static_cast<std::uint8_t>((immediate >> shift) & 0xFFu));
}

void CodeBuffer::mov_r32_r32(Gpr destination, Gpr source) {
    const auto dst = reg_code(destination), src = reg_code(source);
    emit_rex((src & 8u) != 0, false, (dst & 8u) != 0);
    bytes_.push_back(0x89u); // MOV r/m32, r32
    emit_modrm(3u, src, dst);
}

void CodeBuffer::add_r32_imm32(Gpr destination, std::uint32_t immediate) {
    const auto dst = reg_code(destination);
    emit_rex(false, false, (dst & 8u) != 0);
    bytes_.push_back(0x81u);
    emit_modrm(3u, 0u, dst); // /0 ADD r/m32, imm32
    for (unsigned shift = 0; shift < 32; shift += 8)
        bytes_.push_back(static_cast<std::uint8_t>((immediate >> shift) & 0xFFu));
}

void CodeBuffer::sub_r32_imm32(Gpr destination, std::uint32_t immediate) {
    const auto dst = reg_code(destination);
    emit_rex(false, false, (dst & 8u) != 0);
    bytes_.push_back(0x81u);
    emit_modrm(3u, 5u, dst); // /5 SUB r/m32, imm32
    for (unsigned shift = 0; shift < 32; shift += 8)
        bytes_.push_back(static_cast<std::uint8_t>((immediate >> shift) & 0xFFu));
}

void CodeBuffer::and_r32_r32(Gpr destination, Gpr source) {
    const auto dst = reg_code(destination), src = reg_code(source);
    emit_rex((src & 8u) != 0, false, (dst & 8u) != 0);
    bytes_.push_back(0x21u); // AND r/m32, r32
    emit_modrm(3u, src, dst);
}

void CodeBuffer::or_r32_r32(Gpr destination, Gpr source) {
    const auto dst = reg_code(destination), src = reg_code(source);
    emit_rex((src & 8u) != 0, false, (dst & 8u) != 0);
    bytes_.push_back(0x09u); // OR r/m32, r32
    emit_modrm(3u, src, dst);
}

void CodeBuffer::add_r32_r32(Gpr destination, Gpr source) {
    const auto dst = reg_code(destination), src = reg_code(source);
    emit_rex((src & 8u) != 0, false, (dst & 8u) != 0);
    bytes_.push_back(0x01u); // ADD r/m32, r32
    emit_modrm(3u, src, dst);
}

void CodeBuffer::sub_r32_r32(Gpr destination, Gpr source) {
    const auto dst = reg_code(destination), src = reg_code(source);
    emit_rex((src & 8u) != 0, false, (dst & 8u) != 0);
    bytes_.push_back(0x29u); // SUB r/m32, r32
    emit_modrm(3u, src, dst);
}

void CodeBuffer::xor_r32_r32(Gpr destination, Gpr source) {
    const auto dst = reg_code(destination), src = reg_code(source);
    emit_rex((src & 8u) != 0, false, (dst & 8u) != 0);
    bytes_.push_back(0x31u); // XOR r/m32, r32
    emit_modrm(3u, src, dst);
}

// RCX points to GuestState; CPSR at offset 64. Capture all flags before
// any flag-changing instruction. EAX/EDX are volatile scratch registers.
void CodeBuffer::capture_arithmetic_nzcv(bool subtraction) {
    const auto emit = [&](std::initializer_list<std::uint8_t> b) {
        bytes_.insert(bytes_.end(), b.begin(), b.end());
    };
    emit({0x9C,0x58}); // PUSHFQ; POP RAX
    if (subtraction) emit({0x83,0xF0,0x01}); // invert borrow bit
    emit({0x81,0x61,0x40,0xFF,0xFF,0xFF,0x0F}); // preserve CPSR low 28 bits
    // Extract SF, ZF, CF, OF from saved RFLAGS, move into ARM NZCV.
    for (const auto& pair : {std::pair{7u,31u}, {6u,30u}, {0u,29u}, {11u,28u}}) {
        emit({0x89,0xC2}); // MOV EDX,EAX
        if (pair.first) emit({0xC1,0xEA,static_cast<std::uint8_t>(pair.first)});
        emit({0x83,0xE2,0x01,0xC1,0xE2,static_cast<std::uint8_t>(pair.second)});
        emit({0x09,0x51,0x40}); // OR [RCX+64],EDX
    }
}

void CodeBuffer::mul_r32_r32(Gpr destination, Gpr source) {
    const auto rd = reg_code(destination);
    const auto rs = reg_code(source);
    emit_rex(rd & 8, false, rs & 8);
    bytes_.insert(bytes_.end(), {0x0F, 0xAF});
    emit_modrm(3, rd, rs);
}

void CodeBuffer::store_guest_r32(unsigned guest, Gpr source) {
    const auto reg = reg_code(source);
    emit_rex(reg & 8, false, false);
    bytes_.push_back(0x89);
    emit_modrm(1, reg, 1);
    bytes_.push_back(static_cast<std::uint8_t>(guest * 4u));
}

void CodeBuffer::load_guest_r32(Gpr destination, unsigned guest) {
    auto r=reg_code(destination); emit_rex(r & 8,false,false); bytes_.push_back(0x8B); emit_modrm(1,r,1); bytes_.push_back(static_cast<std::uint8_t>(guest*4));
}

void CodeBuffer::shift_guest_r32(Gpr result, Shift shift, unsigned amount) {
    if (amount == 0u) return;

    // Capture the outgoing bit before updating the destination.
    const auto r = reg_code(result);
    const auto carry_bit = shift == Shift::Left ? 32u - amount : amount - 1u;
    emit_rex(false, false, r & 8);
    bytes_.insert(bytes_.end(), {0x0F, 0xBA});
    emit_modrm(3, 4, r); // BT r32,imm8
    bytes_.push_back(static_cast<std::uint8_t>(carry_bit));
    // SETC DL; MOVZX EDX,DL; SHL EDX,29; clear guest C; OR guest CPSR,EDX.
    bytes_.insert(bytes_.end(), {0x0F,0x92,0xC2,0x0F,0xB6,0xD2,0xC1,0xE2,29,
                                 0x81,0x61,0x40,0xFF,0xFF,0xFF,0xDF,0x09,0x51,0x40});
    if (shift == Shift::LogicalRight && amount == 32u) {
        mov_r32_imm32(result, 0u);
        return;
    }
    emit_rex(false, false, r & 8);
    bytes_.push_back(0xC1);
    emit_modrm(3, static_cast<std::uint8_t>(shift), r);
    // ARM ASR #32 produces the same result as host SAR #31.
    bytes_.push_back(static_cast<std::uint8_t>(amount == 32u ? 31u : amount));
}

void CodeBuffer::capture_logical_nz(Gpr result, bool update_carry, bool carry) {
    // TEST result,result sets host SF/ZF even for MOV; preserve guest V and optionally C.
    const auto r = reg_code(result);
    emit_rex(r & 8, false, r & 8);
    bytes_.push_back(0x85); emit_modrm(3,r,r);
    const auto emit = [&](std::initializer_list<std::uint8_t> b) { bytes_.insert(bytes_.end(),b.begin(),b.end()); };
    emit({0x9C,0x58,0x81,0x61,0x40,0xFF,0xFF,0xFF,static_cast<std::uint8_t>(update_carry ? 0x1F : 0x3F)});
    for (const auto& pair : {std::pair{7u,31u}, {6u,30u}}) {
        emit({0x89,0xC2,0xC1,0xEA,static_cast<std::uint8_t>(pair.first),0x83,0xE2,0x01,0xC1,0xE2,static_cast<std::uint8_t>(pair.second),0x09,0x51,0x40});
    }
    if (update_carry && carry) emit({0x81,0x49,0x40,0,0,0,0x20});
}

void CodeBuffer::ret() { bytes_.push_back(0xC3u); }

} // namespace mq3::x64
