#pragma once

#include "instruction_decoder.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace mq3::analysis {

struct AnalyzerOptions {
    std::size_t max_instructions{200000};
    std::size_t max_blocks{50000};
};

struct BasicBlock {
    cpu::Isa isa{cpu::Isa::Arm};
    std::uint32_t start{};
    std::uint32_t end{}; // exclusive
    std::vector<cpu::DecodedInstruction> instructions;
    bool terminated{};
    std::size_t incoming_known_registers{};
};

struct ControlFlowEdge {
    std::uint32_t from{};
    std::uint32_t to{};
    std::string kind;
};

struct AnalysisResult {
    std::vector<BasicBlock> blocks;
    std::vector<ControlFlowEdge> edges;
    std::vector<std::string> diagnostics;
    std::size_t decoded_instructions{};
    std::size_t unrecognized_instructions{};
    std::size_t resolved_indirect_branches{};
    std::size_t unresolved_indirect_branches{};
    std::size_t inter_block_dataflow_iterations{};
    std::size_t inter_block_constants_propagated{};
};

// Analyze mixed ARM/Thumb code mapped at GBA ROM base 0x08000000.
AnalysisResult analyze_mixed(const std::vector<std::uint8_t>& rom,
                             std::uint32_t entry, cpu::Isa entry_isa,
                             AnalyzerOptions options = {});

// Compatibility entry point for ARM reset-vector analysis.
AnalysisResult analyze_arm(const std::vector<std::uint8_t>& rom,
                           std::uint32_t entry,
                           AnalyzerOptions options = {});

} // namespace mq3::analysis
