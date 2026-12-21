#pragma once

#include "control_flow.hpp"
#include "instruction_decoder.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace mq3::ir {

enum class Op {
    Invalid, IntegerAlu, IntegerShift, Load, Store, MultipleLoad, MultipleStore,
    Multiply, Branch, ConditionalBranch, Call, BranchExchange,
    SoftwareInterrupt, StackAdjust, StackTransfer, AddressGeneration, Other
};

enum class MemoryWidth : std::uint8_t { Unknown, Byte, Halfword, Word };

struct MemoryEffect {
    bool present{};
    bool load{};
    MemoryWidth width{MemoryWidth::Unknown};
    bool sign_extend{};
    std::int16_t base_register{-1};
    std::int16_t index_register{-1};
    std::int32_t displacement{};
    bool pre_index{true};
    bool add_offset{true};
    bool writeback{};
};

struct Instruction {
    Op op{Op::Invalid};
    cpu::DecodedInstruction source{};
    // Bit N corresponds to architectural ARM register rN (r0-r15).
    std::uint16_t registers_read{};
    std::uint16_t registers_written{};
    std::uint8_t condition{0xE};
    bool reads_flags{};
    bool writes_flags{};
    MemoryEffect memory{};
    bool has_side_effects{};
    bool terminates_block{};
};

// IR-level block metadata. Addresses remain GBA virtual addresses; they are not
// native-code offsets. Instruction order is identical to the source CFG block.
struct BasicBlock {
    std::uint32_t start{};
    std::uint32_t end{};
    cpu::Isa isa{cpu::Isa::Arm};
    std::vector<Instruction> instructions;
    bool terminated{};
};

// Keep source addresses rather than inventing IR block IDs: CFG edges can point
// to targets that were not decoded into a block (for example, unresolved flow).
struct Edge {
    std::uint32_t from{};
    std::uint32_t to{};
    std::string kind;
};

struct Program {
    std::vector<Instruction> instructions; // convenience for single-block lowering
    std::vector<BasicBlock> blocks;
    std::vector<Edge> edges;
    std::vector<std::string> diagnostics;
    std::size_t rejected{};
    std::size_t source_decoded_instructions{};
    std::size_t source_unrecognized_instructions{};
};

Instruction lower(const cpu::DecodedInstruction& decoded);
Program lower_block(const std::vector<cpu::DecodedInstruction>& decoded);
Program lower_analysis(const analysis::AnalysisResult& analyzed);
const char* op_name(Op op) noexcept;

} // namespace mq3::ir
