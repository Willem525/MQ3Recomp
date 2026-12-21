#pragma once
#include "guest_cpu.hpp"
namespace mq3::cpu {
// Explicit privileged state transition. Invalid modes throw before mutation.
void switch_mode(GuestState& s, unsigned mode);
// PSR transfers for ARM state; reserved fields and T writes are rejected.
// Returns false for a failed condition, throws for unsupported encodings.
bool execute_psr(GuestState& s, std::uint32_t instruction);
}
