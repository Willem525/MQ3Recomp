#include "guest_cpu.hpp"

#include <cstdint>
#include <iostream>
#include <vector>

namespace {
int failures = 0;
void expect(bool ok, const char* name) {
    if (!ok) { std::cerr << "FAIL: " << name << '\n'; ++failures; }
}

mq3::cpu::DecodedInstruction arm_dp(unsigned opcode, bool set_flags, unsigned rn,
                           unsigned rd, unsigned imm8, unsigned condition = 0xEu) {
    const auto raw = (condition << 28u) | (1u << 25u) | (opcode << 21u) |
        (static_cast<unsigned>(set_flags) << 20u) | (rn << 16u) |
        (rd << 12u) | (imm8 & 0xFFu);
    return mq3::cpu::decode_arm(raw, 0x08001000u);
}
}

int main() {
    using namespace mq3::cpu;
    GuestState state;
    state.r[0] = 0xFFFFFFFEu;
    state.r[1] = 3u;
    state.cpsr = 0xA000001Fu;

    std::vector<DecodedInstruction> program{
        decode_arm(0xE3A02005u, 0x08000000u), // MOV r2,#5
        decode_arm(0xE2823007u, 0x08000004u), // ADD r3,r2,#7
        decode_arm(0xE0434001u, 0x08000008u), // SUB r4,r3,r1
        decode_arm(0xE0045001u, 0x0800000Cu), // AND r5,r4,r1
        decode_arm(0xE0256001u, 0x08000010u), // EOR r6,r5,r1
        decode_arm(0xE1867001u, 0x08000014u), // ORR r7,r6,r1
        decode_arm(0xE2808000u, 0x08000018u), // ADD r8,r0,#0 (wrap preserved)
    };
    const auto result = interpret_arm_block(program, state);
    expect(result.executed_instructions == 7u, "seven arithmetic instructions executed");
    expect(result.rejected_instructions == 0u, "supported instruction sequence accepted");
    expect(state.r[2] == 5u, "MOV immediate semantics");
    expect(state.r[3] == 12u, "ADD immediate semantics");
    expect(state.r[4] == 9u, "SUB register semantics");
    expect(state.r[5] == 1u, "AND register semantics");
    expect(state.r[6] == 2u, "EOR register semantics");
    expect(state.r[7] == 3u, "ORR register semantics");
    expect(state.r[8] == 0xFFFFFFFEu, "32-bit arithmetic retains guest width");
    expect(state.cpsr == 0xA000001Fu, "flag-neutral operations preserve CPSR");

    const auto before = state;
    const auto adds = interpret_arm_block({decode_arm(0xE2900001u, 0x08000100u)}, state);
    expect(adds.executed_instructions == 1u, "flag-setting ADDS executes");
    expect(adds.rejected_instructions == 0u, "ADDS is accepted by reference interpreter");
    expect(state.r[0] == before.r[0] + 1u, "ADDS updates destination register");

    const auto pc_use = interpret_arm_block({decode_arm(0xE1A0F000u, 0x08000104u)}, state);
    expect(pc_use.rejected_instructions == 1u, "PC destination rejected");

    // ADDS r0,r0,#1: zero result with carry and no signed overflow.
    state.r[0] = 0xFFFFFFFFu;
    state.cpsr = 0x10000000u;
    const auto adds_wrap = interpret_arm_block({decode_arm(0xE2900001u, 0x08000200u)}, state);
    expect(adds_wrap.executed_instructions == 1u && state.r[0] == 0u,
           "ADDS writes wrapped result");
    expect((state.cpsr & 0xF0000000u) == 0x60000000u,
           "ADDS sets Z and C and clears N and V");

    // ADDS 0x7fffffff + 1 -> 0x80000000, signed overflow.
    state.r[0] = 0x7FFFFFFFu;
    const auto overflow = interpret_arm_block({decode_arm(0xE2900001u, 0x08000204u)}, state);
    expect(overflow.executed_instructions == 1u && state.r[0] == 0x80000000u,
           "ADDS signed overflow result");
    expect((state.cpsr & 0xF0000000u) == 0x90000000u,
           "ADDS sets N and V on signed overflow");

    // CMP r0,#1 with r0=0: negative result and borrow (C clear).
    state.r[0] = 0u;
    const auto cmp = interpret_arm_block({decode_arm(0xE3500001u, 0x08000208u)}, state);
    expect(cmp.executed_instructions == 1u && state.r[0] == 0u,
           "CMP does not write a general register");
    expect((state.cpsr & 0xF0000000u) == 0x80000000u,
           "CMP sets N and clears ZCV for zero minus one");

    // TST r0,r1 sets N/Z while preserving the old C/V bits.
    state.r[0] = 0x80000000u;
    state.r[1] = 0x80000000u;
    state.cpsr = 0x30000000u;
    const auto tst = interpret_arm_block({decode_arm(0xE1100001u, 0x0800020Cu)}, state);
    expect(tst.executed_instructions == 1u, "TST executes");
    expect((state.cpsr & 0xF0000000u) == 0xB0000000u,
           "TST updates N/Z and preserves C/V");

    // Barrel-shifter edge cases: LSL, LSR #0 (=32), RRX and register shift.
    state = GuestState{};
    state.r[0] = 0x80000001u;
    state.cpsr = 0x20000000u; // carry-in = 1
    const auto lsl = interpret_arm_block({decode_arm(0xE1B01080u, 0x08000300u)}, state); // MOVS r1,r0,LSL #1
    expect(lsl.executed_instructions == 1u && state.r[1] == 2u, "LSL #1 result");
    expect((state.cpsr & 0x20000000u) != 0u, "LSL #1 exports bit 31 as carry");

    state.r[0] = 0x80000001u;
    const auto lsr32 = interpret_arm_block({decode_arm(0xE1B02020u, 0x08000304u)}, state); // MOVS r2,r0,LSR #32
    expect(lsr32.executed_instructions == 1u && state.r[2] == 0u, "LSR #0 encoded as 32");
    expect((state.cpsr & 0xF0000000u) == 0x60000000u, "LSR #32 sets Z and carry from bit 31");

    state.r[0] = 3u;
    state.cpsr = 0x20000000u;
    const auto rrx = interpret_arm_block({decode_arm(0xE1B03060u, 0x08000308u)}, state); // MOVS r3,r0,RRX
    expect(rrx.executed_instructions == 1u && state.r[3] == 0x80000001u, "RRX inserts carry into bit 31");
    expect((state.cpsr & 0x20000000u) != 0u, "RRX exports old bit zero as carry");

    state.r[0] = 3u;
    state.r[1] = 2u;
    const auto reg_lsl = interpret_arm_block({decode_arm(0xE1B04110u, 0x0800030Cu)}, state); // MOVS r4,r0,LSL r1
    expect(reg_lsl.executed_instructions == 1u && state.r[4] == 12u, "register-specified LSL");

    // Condition evaluation: EQ executes only when Z=1; NE skips when Z=1.
    state = GuestState{};
    state.cpsr = 0x40000000u;
    const auto eq = interpret_arm_block({decode_arm(0x03A02001u, 0x08000310u)}, state);
    expect(eq.executed_instructions == 1u && state.r[2] == 1u, "EQ instruction executes when Z is set");
    const auto ne = interpret_arm_block({decode_arm(0x13A03002u, 0x08000314u)}, state);
    expect(ne.executed_instructions == 0u && ne.skipped_instructions == 1u && state.r[3] == 0u, "NE instruction is skipped when Z is set");

    // Conditions are derived from NZCV: HI = C && !Z, GE = N == V, LT = N != V.
    state.cpsr = 0x20000000u;
    const auto hi = interpret_arm_block({decode_arm(0x83A04003u, 0x08000318u)}, state);
    expect(hi.executed_instructions == 1u && state.r[4] == 3u, "HI condition executes for C=1,Z=0");
    state.cpsr = 0x90000000u; // N=1, V=1
    const auto ge = interpret_arm_block({decode_arm(0xA3A05006u, 0x0800031Cu)}, state);
    expect(ge.executed_instructions == 1u && state.r[5] == 6u, "GE condition executes when N equals V");
    state.cpsr = 0x80000000u; // N=1, V=0
    const auto lt = interpret_arm_block({decode_arm(0xB3A06007u, 0x08000320u)}, state);
    expect(lt.executed_instructions == 1u && state.r[6] == 7u, "LT condition executes when N differs from V");

    // v0.16: carry-aware arithmetic and the remaining logical data operations.
    state = GuestState{};
    state.r[0] = 0xFFFFFFFFu;
    state.cpsr = 0x20000000u; // ADC carry-in = 1
    auto adc = interpret_arm_block({arm_dp(5u, true, 0u, 2u, 0u)}, state);
    expect(adc.executed_instructions == 1u && state.r[2] == 0u,
           "ADC includes carry-in and wraps at 32 bits");
    expect((state.cpsr & 0xF0000000u) == 0x60000000u,
           "ADCS computes zero and carry without signed overflow");

    state.r[0] = 0u;
    state.cpsr = 0u; // SBC borrow-in = 1
    auto sbc = interpret_arm_block({arm_dp(6u, true, 0u, 3u, 0u)}, state);
    expect(sbc.executed_instructions == 1u && state.r[3] == 0xFFFFFFFFu,
           "SBC subtracts the inverted carry as borrow");
    expect((state.cpsr & 0xF0000000u) == 0x80000000u,
           "SBC reports borrow and negative result");

    state.r[0] = 3u;
    state.cpsr = 0u;
    auto rsb = interpret_arm_block({arm_dp(3u, true, 0u, 4u, 10u)}, state);
    expect(rsb.executed_instructions == 1u && state.r[4] == 7u,
           "RSB reverses subtraction operands");
    expect((state.cpsr & 0xF0000000u) == 0x20000000u,
           "RSBS sets carry for no borrow");

    state.r[0] = 5u;
    state.cpsr = 0x20000000u; // RSC has no borrow-in
    auto rsc = interpret_arm_block({arm_dp(7u, true, 0u, 5u, 12u)}, state);
    expect(rsc.executed_instructions == 1u && state.r[5] == 7u,
           "RSC computes Operand2 minus Rn with carry-in");

    state.r[0] = 0xF0F0u;
    auto bic = interpret_arm_block({arm_dp(14u, false, 0u, 6u, 0x0Fu)}, state);
    expect(bic.executed_instructions == 1u && state.r[6] == 0xF0F0u,
           "BIC clears bits selected by Operand2");
    auto mvn = interpret_arm_block({arm_dp(15u, false, 0u, 7u, 0x0Fu)}, state);
    expect(mvn.executed_instructions == 1u && state.r[7] == 0xFFFFFFF0u,
           "MVN complements Operand2 without requiring Rn");

    // Verify ADC overflow and SBC no-borrow boundaries independently.
    state.r[0] = 0x7FFFFFFFu;
    state.cpsr = 0x20000000u;
    auto adc_overflow = interpret_arm_block({arm_dp(5u, true, 0u, 8u, 0u)}, state);
    expect(adc_overflow.executed_instructions == 1u && state.r[8] == 0x80000000u,
           "ADC signed-boundary result");
    expect((state.cpsr & 0x90000000u) == 0x90000000u,
           "ADCS detects signed overflow");

    state.r[0] = 5u;
    state.cpsr = 0x20000000u;
    auto sbc_no_borrow = interpret_arm_block({arm_dp(6u, true, 0u, 9u, 3u)}, state);
    expect(sbc_no_borrow.executed_instructions == 1u && state.r[9] == 2u,
           "SBC with carry set performs ordinary subtraction");
    expect((state.cpsr & 0x20000000u) != 0u,
           "SBC sets carry when no unsigned borrow occurs");

    if (failures) return 1;
    std::cout << "All guest CPU interpreter tests passed\n";
    return 0;
}
