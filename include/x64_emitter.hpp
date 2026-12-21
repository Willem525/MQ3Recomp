#pragma once

#include <cstdint>
#include <vector>

namespace mq3::x64 {

// Architectural x86-64 general-purpose register encoding (RAX=0 ... R15=15).
enum class Gpr : std::uint8_t {
    Rax = 0, Rcx = 1, Rdx = 2, Rbx = 3,
    Rsp = 4, Rbp = 5, Rsi = 6, Rdi = 7,
    R8 = 8, R9 = 9, R10 = 10, R11 = 11,
    R12 = 12, R13 = 13, R14 = 14, R15 = 15
};

// Emits a deliberately small, auditable subset of x86-64 machine code.
// The output is a byte buffer only: it is not executable memory and does not
// yet implement the ARM guest-state ABI or translate complete IR instructions.
enum class Shift : std::uint8_t { Left = 4, LogicalRight = 5, ArithmeticRight = 7 };

class CodeBuffer {
public:
    void mov_r32_imm32(Gpr destination, std::uint32_t immediate);
    void mov_r32_r32(Gpr destination, Gpr source);
    void add_r32_r32(Gpr destination, Gpr source);
    void add_r32_imm32(Gpr destination, std::uint32_t immediate);
    void sub_r32_imm32(Gpr destination, std::uint32_t immediate);
    void and_r32_r32(Gpr destination, Gpr source);
    void or_r32_r32(Gpr destination, Gpr source);
    void sub_r32_r32(Gpr destination, Gpr source);
    void xor_r32_r32(Gpr destination, Gpr source);
    void mul_r32_r32(Gpr destination, Gpr source);
    void store_guest_r32(unsigned guest, Gpr source);
    void load_guest_r32(Gpr destination, unsigned guest);
    void shift_guest_r32(Gpr result, Shift shift, unsigned amount);
    void capture_logical_nz(Gpr result, bool update_carry, bool carry);
    void capture_arithmetic_nzcv(bool subtraction);
    void ret();

    const std::vector<std::uint8_t>& bytes() const noexcept { return bytes_; }
    std::vector<std::uint8_t> take() && noexcept { return std::move(bytes_); }
    void clear() noexcept { bytes_.clear(); }

private:
    void emit_rex(bool r, bool x, bool b);
    void emit_modrm(std::uint8_t mod, std::uint8_t reg, std::uint8_t rm);
    std::vector<std::uint8_t> bytes_;
};

} // namespace mq3::x64
