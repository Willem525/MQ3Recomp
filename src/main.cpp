#include "rom_identity.hpp"
#include "control_flow.hpp"
#include "gba_rom.hpp"
#include "instruction_decoder.hpp"

#include <exception>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <string_view>

namespace {
void print_header(const mq3::GbaRom& rom) {
    const auto& h = rom.header();
    std::cout << "Magical Quest 3 Recompiler - static analysis milestone\n"
              << "----------------------------------------------------\n"
              << "File size: " << rom.size() << " bytes\n"
              << "Title: " << h.title << '\n'
              << "Game code: " << h.game_code << '\n'
              << "Maker code: " << h.maker_code << '\n'
              << "ROM version: " << static_cast<unsigned>(h.version) << '\n'
              << "Header checksum: " << (h.checksum_valid ? "valid" : "INVALID") << '\n'
              << "Reset vector instruction: 0x" << std::hex << std::uppercase
              << std::setw(8) << std::setfill('0') << rom.reset_instruction() << std::dec << '\n';
}
}

int main(int argc, char** argv) {
    const bool analyze = argc == 3 && (std::string_view(argv[1]) == "--analyze" ||
                                    std::string_view(argv[1]) == "--analyze-arm");
    if (argc != 2 && !analyze) {
        std::cerr << "Usage: mq3recomp <path-to-gba-rom>\n"
                     "       mq3recomp --analyze <path-to-gba-rom>\n";
        return 2;
    }

    try {
        const auto path = std::filesystem::path(argv[analyze ? 2 : 1]);
        const auto rom = mq3::GbaRom::load(path);
        mq3::require_target_rom(rom);
        print_header(rom);
        if (rom.header().game_code != "BMQE")
            std::cerr << "Warning: this does not appear to be the expected BMQE build.\n";

        const auto reset = mq3::cpu::decode_arm(rom.reset_instruction(), 0x08000000u);
        std::cout << "Reset decode: " << reset.mnemonic << " ("
                  << mq3::cpu::kind_name(reset.kind) << ")\n";
        if (reset.target)
            std::cout << "Reset branch target: 0x" << std::hex << std::uppercase
                      << *reset.target << std::dec << '\n';

        if (!analyze) {
            std::cout << "\nUse --analyze-arm to run bounded ARM-state control-flow discovery.\n";
            return rom.header().checksum_valid ? 0 : 1;
        }

        const auto result = mq3::analysis::analyze_mixed(rom.bytes(), 0x08000000u, mq3::cpu::Isa::Arm);
        std::cout << "\nMixed ARM/Thumb control-flow summary\n"
                  << "Basic blocks: " << result.blocks.size() << '\n'
                  << "Decoded instructions: " << result.decoded_instructions << '\n'
                  << "Unrecognized instructions: " << result.unrecognized_instructions << '\n'
                  << "CFG edges: " << result.edges.size() << '\n'
                  << "Resolved indirect branches: " << result.resolved_indirect_branches << '\n'
                  << "Unresolved indirect branches: " << result.unresolved_indirect_branches << '\n'
                  << "Inter-block dataflow iterations: " << result.inter_block_dataflow_iterations << '\n'
                  << "Known register facts at block entries: " << result.inter_block_constants_propagated << '\n';
        for (const auto& block : result.blocks) {
            std::cout << "  " << (block.isa == mq3::cpu::Isa::Arm ? "ARM" : "Thumb")
                      << " block 0x" << std::hex << std::uppercase << block.start
                      << "..0x" << block.end << std::dec
                      << " (" << block.instructions.size() << " instructions, "
                      << block.incoming_known_registers << " incoming constants)\n";
            for (const auto& insn : block.instructions) {
                std::cout << "    0x" << std::hex << std::uppercase << insn.address
                          << ": " << insn.mnemonic << " [0x" << insn.raw << "]"
                          << std::dec << '\n';
            }
        }
        for (const auto& edge : result.edges)
            std::cout << "  edge 0x" << std::hex << std::uppercase << edge.from
                      << " -> 0x" << edge.to << std::dec << " (" << edge.kind << ")\n";
        for (const auto& diagnostic : result.diagnostics)
            std::cout << "  diagnostic: " << diagnostic << '\n';

        std::cout << "\nLimitations: constant evaluation is conservative and supports selected "
                     "ARM/Thumb operations. Inter-block propagation uses equal-constant joins, "
                     "but does not yet resolve new indirect targets in a second discovery pass, "
                     "model call clobbers, CPSR flags, memory aliases, full code/data separation, "
                     "exception semantics, or native code generation.\n";
        return rom.header().checksum_valid ? 0 : 1;
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << '\n';
        return 1;
    }
}
