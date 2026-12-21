#include "guest_cpu.hpp"

#include <cstdint>
#include <iostream>
#include <vector>

namespace {
int failures = 0;
void expect(bool ok, const char* label) {
    if (!ok) { std::cerr << "FAIL: " << label << '\n'; ++failures; }
}
}

int main() {
    using namespace mq3::cpu;
    GuestMemory memory;
    GuestState state{};
    state.r[0] = GuestMemory::kEwramBase + 0x100u;
    state.r[1] = 0x11223344u;
    state.r[2] = 0x55667788u;

    auto stm = decode_arm(0xE8A00006u, 0x08000000u); // STMIA r0!,{r1,r2}
    auto result = interpret_arm_block({stm}, state, memory);
    expect(result.executed_instructions == 1u && result.rejected_instructions == 0u,
           "ARM STMIA executes");
    expect(state.r[0] == GuestMemory::kEwramBase + 0x108u, "ARM STMIA writes back base");
    expect(memory.read32(GuestMemory::kEwramBase + 0x100u).value == 0x11223344u,
           "ARM STMIA stores lowest register first");
    expect(memory.read32(GuestMemory::kEwramBase + 0x104u).value == 0x55667788u,
           "ARM STMIA stores second register");

    state.r[0] = GuestMemory::kEwramBase + 0x100u;
    state.r[1] = state.r[2] = 0u;
    auto ldm = decode_arm(0xE8B00006u, 0x08000004u); // LDMIA r0!,{r1,r2}
    result = interpret_arm_block({ldm}, state, memory);
    expect(result.executed_instructions == 1u && state.r[1] == 0x11223344u &&
           state.r[2] == 0x55667788u, "ARM LDMIA restores registers");
    expect(state.r[0] == GuestMemory::kEwramBase + 0x108u, "ARM LDMIA writes back base");

    // Verify the other two address directions: IB starts at base+4; DA starts
    // at base-4*(count-1), while both write back by the full transfer size.
    memory.write32(GuestMemory::kEwramBase + 0x124u, 0xABCDEF01u);
    memory.write32(GuestMemory::kEwramBase + 0x128u, 0x10203040u);
    state.r[0] = GuestMemory::kEwramBase + 0x120u;
    result = interpret_arm_block({decode_arm(0xE9B00006u, 0x08000006u)}, state, memory); // LDMIB
    expect(result.executed_instructions == 1u && state.r[1] == 0xABCDEF01u &&
           state.r[2] == 0x10203040u, "ARM LDMIB starts above base");
    expect(state.r[0] == GuestMemory::kEwramBase + 0x128u, "ARM LDMIB writeback");

    memory.write32(GuestMemory::kEwramBase + 0x140u, 0x31415926u);
    memory.write32(GuestMemory::kEwramBase + 0x144u, 0x27182818u);
    state.r[0] = GuestMemory::kEwramBase + 0x144u;
    result = interpret_arm_block({decode_arm(0xE8300006u, 0x08000007u)}, state, memory); // LDMDA
    expect(result.executed_instructions == 1u && state.r[1] == 0x31415926u &&
           state.r[2] == 0x27182818u, "ARM LDMDA starts below base");
    expect(state.r[0] == GuestMemory::kEwramBase + 0x13Cu, "ARM LDMDA writeback");

    // DB mode: STMFD sp!,{r0,r1,lr}, the ARM full-descending stack convention.
    state = GuestState{};
    state.r[13] = GuestMemory::kIwramBase + 0x100u;
    state.r[0] = 0xA0A0A0A0u;
    state.r[1] = 0xB1B1B1B1u;
    state.r[14] = 0xEEEEEEEEu;
    auto stmdb = decode_arm(0xE92D4003u, 0x08000008u);
    result = interpret_arm_block({stmdb}, state, memory);
    expect(result.executed_instructions == 1u && state.r[13] == GuestMemory::kIwramBase + 0xF4u,
           "ARM STMDB decrements SP by complete list size");
    expect(memory.read32(GuestMemory::kIwramBase + 0xF4u).value == 0xA0A0A0A0u &&
           memory.read32(GuestMemory::kIwramBase + 0xF8u).value == 0xB1B1B1B1u &&
           memory.read32(GuestMemory::kIwramBase + 0xFCu).value == 0xEEEEEEEEu,
           "ARM STMDB stores registers in ascending register order");

    // Thumb PUSH {r0,r1,lr} and POP {r0,r1}.
    state = GuestState{};
    state.r[13] = GuestMemory::kEwramBase + 0x200u;
    state.r[0] = 0x01020304u;
    state.r[1] = 0x11121314u;
    state.r[14] = 0x21222324u;
    result = interpret_arm_block({decode_thumb(0xB503u, 0x0800000Cu)}, state, memory);
    expect(result.executed_instructions == 1u && state.r[13] == GuestMemory::kEwramBase + 0x1F4u,
           "Thumb PUSH includes LR and decrements SP");
    expect(memory.read32(GuestMemory::kEwramBase + 0x1F4u).value == 0x01020304u &&
           memory.read32(GuestMemory::kEwramBase + 0x1F8u).value == 0x11121314u &&
           memory.read32(GuestMemory::kEwramBase + 0x1FCu).value == 0x21222324u,
           "Thumb PUSH stores r0,r1,LR in order");
    state.r[0] = state.r[1] = 0u;
    result = interpret_arm_block({decode_thumb(0xBC03u, 0x0800000Eu)}, state, memory);
    expect(result.executed_instructions == 1u && state.r[0] == 0x01020304u &&
           state.r[1] == 0x11121314u, "Thumb POP restores registers");
    expect(state.r[13] == GuestMemory::kEwramBase + 0x1FCu,
           "Thumb POP increments SP by transferred words");

    // Thumb STMIA/LDMIA always use IA and write back the base.
    state = GuestState{};
    state.r[0] = GuestMemory::kIwramBase + 0x80u;
    state.r[1] = 0xCAFEBABEu;
    state.r[2] = 0xDEADC0DEu;
    result = interpret_arm_block({decode_thumb(0xC006u, 0x08000010u)}, state, memory);
    expect(result.executed_instructions == 1u && state.r[0] == GuestMemory::kIwramBase + 0x88u,
           "Thumb STMIA writes back base");
    state.r[0] = GuestMemory::kIwramBase + 0x80u;
    state.r[1] = state.r[2] = 0u;
    result = interpret_arm_block({decode_thumb(0xC806u, 0x08000012u)}, state, memory);
    expect(result.executed_instructions == 1u && state.r[1] == 0xCAFEBABEu &&
           state.r[2] == 0xDEADC0DEu, "Thumb LDMIA restores registers");
    expect(state.r[0] == GuestMemory::kIwramBase + 0x88u,
           "Thumb LDMIA writes back base");

    // ARM LDM/STM may include PC. LDM writes an aligned ARM-state target;
    // STM stores the architecturally visible pipelined PC value.
    state = GuestState{};
    state.r[0] = GuestMemory::kEwramBase + 0x300u;
    memory.write32(state.r[0], 0x08004567u);
    memory.write32(state.r[0] + 4u, 0x12345678u);
    result = interpret_arm_block({decode_arm(0xE8B08002u, 0x08000100u)}, state, memory); // LDMIA r0!,{r1,pc}
    expect(result.executed_instructions == 1u && state.r[1] == 0x08004567u &&
           state.r[15] == 0x12345678u, "ARM LDMIA loads PC and aligns target");
    expect(state.r[0] == GuestMemory::kEwramBase + 0x308u,
           "ARM LDMIA with PC performs base writeback");

    state = GuestState{};
    state.r[0] = GuestMemory::kEwramBase + 0x320u;
    state.r[1] = 0xA1B2C3D4u;
    result = interpret_arm_block({decode_arm(0xE8A08002u, 0x08000200u)}, state, memory); // STMIA r0!,{r1,pc}
    expect(result.executed_instructions == 1u &&
           memory.read32(GuestMemory::kEwramBase + 0x320u).value == 0xA1B2C3D4u &&
           memory.read32(GuestMemory::kEwramBase + 0x324u).value == 0x0800020Cu &&
           state.r[0] == GuestMemory::kEwramBase + 0x328u,
           "ARM STMIA stores PC as instruction address plus 12");

    // Invalid whole-range transfer must not partially modify memory or registers.
    state = GuestState{};
    state.r[0] = GuestMemory::kEwramBase + GuestMemory::kEwramSize - 4u;
    state.r[1] = 0xFFFFFFFFu;
    const auto rejected_store = interpret_arm_block({decode_arm(0xE8A00006u, 0x08000014u)}, state, memory);
    expect(rejected_store.rejected_instructions == 1u && state.r[0] ==
           GuestMemory::kEwramBase + GuestMemory::kEwramSize - 4u,
           "out-of-range STM rejects without base writeback");
    expect(memory.read32(GuestMemory::kEwramBase + GuestMemory::kEwramSize - 4u).value == 0u,
           "out-of-range STM performs no partial store");

    // Reject unpredictable base-in-list/writeback and unsupported POP PC.
    state = GuestState{};
    state.r[0] = GuestMemory::kEwramBase;
    const auto overlap = interpret_arm_block({decode_arm(0xE8A00003u, 0x08000018u)}, state, memory);
    expect(overlap.rejected_instructions == 1u, "STM base/list overlap rejected conservatively");
    state.r[13] = GuestMemory::kEwramBase;
    const auto pop_pc = interpret_arm_block({decode_thumb(0xBD00u, 0x0800001Au)}, state, memory);
    expect(pop_pc.rejected_instructions == 1u, "POP PC rejected until interworking is modeled");

    if (failures == 0) std::cout << "All multiple-transfer tests passed\n";
    return failures == 0 ? 0 : 1;
}
