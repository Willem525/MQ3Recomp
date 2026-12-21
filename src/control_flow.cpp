#include "control_flow.hpp"

#include <algorithm>
#include <array>
#include <deque>
#include <iomanip>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <tuple>
#include <unordered_set>

namespace mq3::analysis {
namespace {
constexpr std::uint32_t kRomBase = 0x08000000u;
using WorkItem = std::pair<std::uint32_t, cpu::Isa>;

std::string hex_address(std::uint32_t value) {
    std::ostringstream out;
    out << "0x" << std::hex << std::uppercase << value;
    return out.str();
}
bool in_rom(const std::vector<std::uint8_t>& rom, std::uint32_t address, std::size_t size) {
    return address >= kRomBase &&
        static_cast<std::uint64_t>(address - kRomBase) + size <= rom.size();
}
std::uint16_t read16(const std::vector<std::uint8_t>& rom, std::uint32_t address) {
    const auto o = static_cast<std::size_t>(address - kRomBase);
    return static_cast<std::uint16_t>(rom[o] | (static_cast<std::uint16_t>(rom[o + 1]) << 8));
}
std::uint32_t read32(const std::vector<std::uint8_t>& rom, std::uint32_t address) {
    const auto o = static_cast<std::size_t>(address - kRomBase);
    return static_cast<std::uint32_t>(rom[o]) |
        (static_cast<std::uint32_t>(rom[o + 1]) << 8) |
        (static_cast<std::uint32_t>(rom[o + 2]) << 16) |
        (static_cast<std::uint32_t>(rom[o + 3]) << 24);
}
std::uint32_t align_target(std::uint32_t raw, cpu::Isa& isa) {
    if ((raw & 1u) != 0u) { isa = cpu::Isa::Thumb; return raw & ~1u; }
    isa = cpu::Isa::Arm; return raw & ~3u;
}

using KnownRegisters = std::array<std::optional<std::uint32_t>, 16>;

std::optional<std::uint32_t> arm_operand2(const cpu::DecodedInstruction& insn,
                                          const KnownRegisters& known) {
    if (insn.immediate_operand) return insn.immediate_value;
    if (!insn.rm || !known[*insn.rm] || insn.shift_by_register) return std::nullopt;
    auto value = *known[*insn.rm];
    const auto amount = insn.shift_amount.value_or(0);
    switch (insn.shift_type) {
    case cpu::ShiftType::None: return value;
    case cpu::ShiftType::Lsl: return amount == 0 ? value : value << amount;
    case cpu::ShiftType::Lsr: return amount == 0 ? 0u : value >> amount;
    case cpu::ShiftType::Asr:
        if (amount == 0) return (value & 0x80000000u) ? 0xFFFFFFFFu : 0u;
        return static_cast<std::uint32_t>(static_cast<std::int32_t>(value) >> amount);
    case cpu::ShiftType::Ror:
        if (amount == 0) return std::nullopt; // RRX depends on CPSR.C.
        return (value >> amount) | (value << (32u - amount));
    case cpu::ShiftType::Rrx: return std::nullopt;
    }
    return std::nullopt;
}

std::optional<std::uint32_t> evaluate_written_value(const cpu::DecodedInstruction& insn,
                                                     const KnownRegisters& known) {
    if (!insn.rd || *insn.rd >= known.size()) return std::nullopt;
    const auto rd = *insn.rd;
    if (insn.isa == cpu::Isa::Arm) {
        if (insn.condition != 0xEu || insn.kind != cpu::InstructionKind::DataProcessing || !insn.opcode)
            return std::nullopt;
        const auto op = *insn.opcode;
        const auto rhs = arm_operand2(insn, known);
        if (op == 13u) return rhs; // MOV
        if (op == 15u) return rhs ? std::optional<std::uint32_t>(~*rhs) : std::nullopt; // MVN
        if (!insn.rn || !known[*insn.rn] || !rhs) return std::nullopt;
        const auto lhs = *known[*insn.rn];
        switch (op) {
        case 0: return lhs & *rhs;  // AND
        case 1: return lhs ^ *rhs;  // EOR
        case 2: return lhs - *rhs;  // SUB
        case 3: return *rhs - lhs;  // RSB
        case 4: return lhs + *rhs;  // ADD
        case 12: return lhs | *rhs; // ORR
        case 14: return lhs & ~*rhs; // BIC
        default: return std::nullopt; // Carry-dependent and test operations.
        }
    }

    switch (insn.kind) {
    case cpu::InstructionKind::MoveCompareAddSubtractImmediate:
        if (!insn.opcode || !insn.immediate_value) return std::nullopt;
        if (*insn.opcode == 0u) return insn.immediate_value;
        if (!known[rd]) return std::nullopt;
        if (*insn.opcode == 2u) return *known[rd] + *insn.immediate_value;
        if (*insn.opcode == 3u) return *known[rd] - *insn.immediate_value;
        return std::nullopt; // CMP does not write Rd.
    case cpu::InstructionKind::AddSubtract: {
        if (!insn.opcode || !insn.rn || !known[*insn.rn]) return std::nullopt;
        std::optional<std::uint32_t> rhs = insn.immediate_operand
            ? insn.immediate_value
            : (insn.rm ? known[*insn.rm] : std::nullopt);
        if (!rhs) return std::nullopt;
        return *insn.opcode == 0u ? *known[*insn.rn] + *rhs : *known[*insn.rn] - *rhs;
    }
    case cpu::InstructionKind::ShiftImmediate: {
        if (!insn.opcode || !insn.rm || !known[*insn.rm]) return std::nullopt;
        const auto value = *known[*insn.rm];
        const auto amount = insn.shift_amount.value_or(0);
        if (*insn.opcode == 0u) return amount == 0 ? value : value << amount;
        if (*insn.opcode == 1u) return amount == 0 ? 0u : value >> amount;
        if (*insn.opcode == 2u) {
            if (amount == 0) return (value & 0x80000000u) ? 0xFFFFFFFFu : 0u;
            return static_cast<std::uint32_t>(static_cast<std::int32_t>(value) >> amount);
        }
        return std::nullopt;
    }
    case cpu::InstructionKind::DataProcessingRegister: {
        if (!insn.opcode || !insn.rm || !known[*insn.rm]) return std::nullopt;
        const auto rhs = *known[*insn.rm];
        const auto lhs = known[rd];
        switch (*insn.opcode) {
        case 0: return lhs ? std::optional<std::uint32_t>(*lhs & rhs) : std::nullopt;
        case 1: return lhs ? std::optional<std::uint32_t>(*lhs ^ rhs) : std::nullopt;
        case 2: return lhs ? std::optional<std::uint32_t>((rhs & 0xFFu) >= 32u ? 0u : (*lhs << (rhs & 0xFFu))) : std::nullopt;
        case 3: return lhs ? std::optional<std::uint32_t>((rhs & 0xFFu) >= 32u ? 0u : (*lhs >> (rhs & 0xFFu))) : std::nullopt;
        case 4:
            if (!lhs) return std::nullopt;
            if ((rhs & 0xFFu) >= 32u) return (*lhs & 0x80000000u) ? 0xFFFFFFFFu : 0u;
            return static_cast<std::uint32_t>(static_cast<std::int32_t>(*lhs) >> (rhs & 0xFFu));
        case 7: { const auto n = rhs & 31u; return n == 0 ? std::optional<std::uint32_t>(rhs) : std::optional<std::uint32_t>((rhs >> n) | (rhs << (32u - n))); }
        case 9: return 0u - rhs;
        case 12: return lhs ? std::optional<std::uint32_t>(*lhs | rhs) : std::nullopt;
        case 13: return lhs ? std::optional<std::uint32_t>(*lhs * rhs) : std::nullopt;
        case 14: return lhs ? std::optional<std::uint32_t>(*lhs & ~rhs) : std::nullopt;
        case 15: return ~rhs;
        default: return std::nullopt; // ADC/SBC and flag-only operations need more state.
        }
    }
    case cpu::InstructionKind::HighRegisterOperation:
        if (!insn.opcode || !insn.rm || !known[*insn.rm]) return std::nullopt;
        if (*insn.opcode == 2u) return known[*insn.rm]; // MOV
        if (*insn.opcode == 0u && known[rd]) return *known[rd] + *known[*insn.rm]; // ADD
        return std::nullopt;
    case cpu::InstructionKind::LoadAddress:
        if (insn.target) return insn.target;
        if (insn.rn && known[*insn.rn] && insn.offset) return *known[*insn.rn] + *insn.offset;
        return std::nullopt;
    default: return std::nullopt;
    }
}
} // namespace

AnalysisResult analyze_mixed(const std::vector<std::uint8_t>& rom,
                             std::uint32_t entry, cpu::Isa entry_isa,
                             AnalyzerOptions options) {
    AnalysisResult result;
    const auto alignment = entry_isa == cpu::Isa::Arm ? 4u : 2u;
    if ((entry % alignment) != 0u) {
        result.diagnostics.push_back("Entry has invalid alignment: " + hex_address(entry));
        return result;
    }
    if (!in_rom(rom, entry, entry_isa == cpu::Isa::Arm ? 4u : 2u)) {
        result.diagnostics.push_back("Entry is outside mapped ROM: " + hex_address(entry));
        return result;
    }

    std::deque<WorkItem> pending{{entry, entry_isa}};
    std::set<WorkItem> queued{{entry, entry_isa}};
    std::set<WorkItem> decoded;
    std::set<WorkItem> block_starts;
    auto enqueue = [&](std::uint32_t address, cpu::Isa isa) {
        const auto align = isa == cpu::Isa::Arm ? 4u : 2u;
        if ((address % align) != 0u) {
            result.diagnostics.push_back("Rejected misaligned target " + hex_address(address));
            return;
        }
        if (!in_rom(rom, address, isa == cpu::Isa::Arm ? 4u : 2u)) {
            result.diagnostics.push_back("Target outside ROM: " + hex_address(address));
            return;
        }
        WorkItem item{address, isa};
        if (queued.insert(item).second) pending.push_back(item);
    };

    while (!pending.empty()) {
        if (result.blocks.size() >= options.max_blocks) {
            result.diagnostics.push_back("Block limit reached; analysis truncated."); break;
        }
        const auto [start, isa] = pending.front(); pending.pop_front();
        if (decoded.contains({start, isa})) continue;
        block_starts.insert({start, isa});
        BasicBlock block; block.isa = isa; block.start = start;
        auto pc = start;
        KnownRegisters known{};

        while (result.decoded_instructions < options.max_instructions) {
            const auto width = isa == cpu::Isa::Arm ? 4u : 2u;
            if (!in_rom(rom, pc, width)) break;
            if (pc != start && (block_starts.contains({pc, isa}) || decoded.contains({pc, isa}))) break;

            cpu::DecodedInstruction insn;
            if (isa == cpu::Isa::Arm) {
                insn = cpu::decode_arm(read32(rom, pc), pc);
            } else {
                const auto first = read16(rom, pc);
                std::optional<std::uint16_t> second;
                if ((first & 0xF800u) == 0xF000u && in_rom(rom, pc + 2u, 2u))
                    second = read16(rom, pc + 2u);
                insn = cpu::decode_thumb(first, pc, second);
            }
            decoded.insert({pc, isa});
            ++result.decoded_instructions;
            if (!insn.recognized) ++result.unrecognized_instructions;
            block.instructions.push_back(insn);
            pc += insn.size;

            // Literal loads are safe constant sources for this limited analysis.
            if (isa == cpu::Isa::Arm && insn.condition == 0xEu &&
                insn.kind == cpu::InstructionKind::SingleDataTransfer && insn.load && insn.rn && *insn.rn == 15u && insn.rd && insn.offset &&
                insn.pre_index && !insn.writeback) {
                const auto literal = static_cast<std::uint32_t>(insn.address + 8u +
                    (insn.add_offset ? *insn.offset : (0u - *insn.offset)));
                if (in_rom(rom, literal, 4u)) known[*insn.rd] = read32(rom, literal);
            } else if (isa == cpu::Isa::Thumb && insn.kind == cpu::InstructionKind::LiteralLoad &&
                       insn.rd && insn.target && in_rom(rom, *insn.target, 4u)) {
                known[*insn.rd] = read32(rom, *insn.target);
            } else if (insn.rd && *insn.rd < known.size()) {
                const bool writes_destination = !(
                    (isa == cpu::Isa::Thumb && insn.kind == cpu::InstructionKind::MoveCompareAddSubtractImmediate &&
                     insn.opcode && *insn.opcode == 1u) ||
                    (isa == cpu::Isa::Thumb && insn.kind == cpu::InstructionKind::DataProcessingRegister &&
                     insn.opcode && (*insn.opcode == 8u || *insn.opcode == 10u || *insn.opcode == 11u)) ||
                    (isa == cpu::Isa::Thumb && insn.kind == cpu::InstructionKind::HighRegisterOperation &&
                     insn.opcode && (*insn.opcode == 1u || *insn.opcode == 3u)));
                if (writes_destination) {
                    const auto value = evaluate_written_value(insn, known);
                    known[*insn.rd] = value;
                }
            }

            if (insn.flow == cpu::FlowKind::DirectBranch && insn.target) {
                block.terminated = true; enqueue(*insn.target, isa);
                result.edges.push_back({start, *insn.target, "branch"}); break;
            }
            if (insn.flow == cpu::FlowKind::ConditionalBranch && insn.target) {
                block.terminated = true; enqueue(*insn.target, isa); enqueue(pc, isa);
                result.edges.push_back({start, *insn.target, "conditional-true"});
                result.edges.push_back({start, pc, "conditional-false"}); break;
            }
            if (insn.flow == cpu::FlowKind::Call && insn.target) {
                block.terminated = true; enqueue(*insn.target, isa); enqueue(pc, isa);
                result.edges.push_back({start, *insn.target, "call"});
                result.edges.push_back({start, pc, "return-continuation"}); break;
            }
            if (insn.flow == cpu::FlowKind::IndirectBranch) {
                block.terminated = true;
                if (insn.rm && known[*insn.rm]) {
                    const auto raw = *known[*insn.rm];
                    cpu::Isa target_isa{};
                    const auto target = align_target(raw, target_isa);
                    if (in_rom(rom, target, target_isa == cpu::Isa::Arm ? 4u : 2u)) {
                        enqueue(target, target_isa);
                        const auto label = target_isa == cpu::Isa::Thumb ? "indirect-to-thumb" : "indirect-to-arm";
                        result.edges.push_back({start, target, label});
                        ++result.resolved_indirect_branches;
                        result.diagnostics.push_back("Resolved indirect branch at " + hex_address(insn.address) +
                            " to " + hex_address(target) + (target_isa == cpu::Isa::Thumb ? " (Thumb)." : " (ARM)."));
                    } else {
                        ++result.unresolved_indirect_branches;
                        result.diagnostics.push_back("Indirect target outside ROM at " + hex_address(insn.address));
                    }
                } else {
                    ++result.unresolved_indirect_branches;
                    result.diagnostics.push_back("Indirect branch at " + hex_address(insn.address) +
                        " (" + std::string(insn.mnemonic) + "); target unresolved.");
                }
                break;
            }
            if (insn.flow == cpu::FlowKind::SoftwareInterrupt) {
                block.terminated = true;
                result.diagnostics.push_back("Software interrupt at " + hex_address(insn.address) + "; handler unresolved.");
                break;
            }
            if (!insn.recognized)
                result.diagnostics.push_back("Unrecognized " + std::string(isa == cpu::Isa::Arm ? "ARM" : "Thumb") +
                    " instruction at " + hex_address(insn.address));
        }
        block.end = pc;
        if (!block.instructions.empty()) result.blocks.push_back(std::move(block));
    }
    if (result.decoded_instructions >= options.max_instructions)
        result.diagnostics.push_back("Instruction limit reached; analysis truncated.");
    std::sort(result.blocks.begin(), result.blocks.end(), [](const BasicBlock& a, const BasicBlock& b) {
        return std::tie(a.start, a.isa) < std::tie(b.start, b.isa);
    });

    // Forward must-analysis: a register remains constant at a join only when
    // every reachable predecessor supplies the same value. Calls are excluded
    // because this milestone does not model the game's calling convention.
    using RegisterState = KnownRegisters;
    const auto block_count = result.blocks.size();
    std::map<WorkItem, std::size_t> block_index;
    for (std::size_t i = 0; i < block_count; ++i)
        block_index[{result.blocks[i].start, result.blocks[i].isa}] = i;

    std::vector<RegisterState> incoming(block_count);
    std::vector<bool> reachable(block_count, false);
    std::deque<std::size_t> dataflow_queue;
    const auto entry_it = block_index.find({entry, entry_isa});
    if (entry_it != block_index.end()) {
        reachable[entry_it->second] = true;
        dataflow_queue.push_back(entry_it->second);
    }

    auto merge_state = [&](std::size_t destination, const RegisterState& state) {
        bool changed = false;
        if (!reachable[destination]) {
            incoming[destination] = state;
            reachable[destination] = true;
            changed = true;
        } else {
            for (std::size_t r = 0; r < state.size(); ++r) {
                if (incoming[destination][r] &&
                    incoming[destination][r] != state[r]) {
                    incoming[destination][r].reset();
                    changed = true;
                }
            }
        }
        if (changed) dataflow_queue.push_back(destination);
    };

    while (!dataflow_queue.empty()) {
        const auto index = dataflow_queue.front();
        dataflow_queue.pop_front();
        ++result.inter_block_dataflow_iterations;
        const auto& block = result.blocks[index];
        auto state = incoming[index];

        for (const auto& insn : block.instructions) {
            if (block.isa == cpu::Isa::Arm && insn.condition == 0xEu &&
                insn.kind == cpu::InstructionKind::SingleDataTransfer && insn.load &&
                insn.rn && *insn.rn == 15u && insn.rd && insn.offset &&
                insn.pre_index && !insn.writeback) {
                const auto literal = static_cast<std::uint32_t>(insn.address + 8u +
                    (insn.add_offset ? *insn.offset : (0u - *insn.offset)));
                if (in_rom(rom, literal, 4u)) state[*insn.rd] = read32(rom, literal);
                else state[*insn.rd].reset();
            } else if (block.isa == cpu::Isa::Thumb &&
                       insn.kind == cpu::InstructionKind::LiteralLoad && insn.rd &&
                       insn.target && in_rom(rom, *insn.target, 4u)) {
                state[*insn.rd] = read32(rom, *insn.target);
            } else if (insn.rd && *insn.rd < state.size()) {
                const bool writes_destination = !(
                    (block.isa == cpu::Isa::Thumb &&
                     insn.kind == cpu::InstructionKind::MoveCompareAddSubtractImmediate &&
                     insn.opcode && *insn.opcode == 1u) ||
                    (block.isa == cpu::Isa::Thumb &&
                     insn.kind == cpu::InstructionKind::DataProcessingRegister &&
                     insn.opcode && (*insn.opcode == 8u || *insn.opcode == 10u || *insn.opcode == 11u)) ||
                    (block.isa == cpu::Isa::Thumb &&
                     insn.kind == cpu::InstructionKind::HighRegisterOperation &&
                     insn.opcode && (*insn.opcode == 1u || *insn.opcode == 3u)));
                if (writes_destination)
                    state[*insn.rd] = evaluate_written_value(insn, state);
            }
        }

        for (const auto& edge : result.edges) {
            if (edge.from != block.start || edge.kind == "call" ||
                edge.kind == "return-continuation") continue;
            cpu::Isa target_isa = block.isa;
            if (edge.kind == "indirect-to-thumb") target_isa = cpu::Isa::Thumb;
            else if (edge.kind == "indirect-to-arm") target_isa = cpu::Isa::Arm;
            const auto target_it = block_index.find({edge.to, target_isa});
            if (target_it != block_index.end()) merge_state(target_it->second, state);
        }
    }

    for (std::size_t i = 0; i < block_count; ++i) {
        if (!reachable[i]) continue;
        for (const auto& value : incoming[i])
            if (value) ++result.blocks[i].incoming_known_registers;
        result.inter_block_constants_propagated += result.blocks[i].incoming_known_registers;
    }
    return result;
}

AnalysisResult analyze_arm(const std::vector<std::uint8_t>& rom, std::uint32_t entry,
                           AnalyzerOptions options) {
    return analyze_mixed(rom, entry, cpu::Isa::Arm, options);
}
} // namespace mq3::analysis
