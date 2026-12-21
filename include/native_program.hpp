#pragma once
#include "native_memory.hpp"
#include <unordered_map>
#include <filesystem>
namespace mq3::x64 {
enum class StopReason { Exit, MissingBlock, Budget };
struct RunResult { StopReason reason; std::size_t blocks; };
class PreparedProgram {
public:
    struct Entry {
        NativeEntry native;
        MemoryEntry memory;
        std::uint32_t next;
        bool branch;

        void execute(cpu::GuestState& state, cpu::GuestMemory* bus) const {
            if (memory) memory(state, *bus);
            else native(state);
            if (!branch) state.r[15] = next;
        }
    };
private:
    std::unordered_map<std::uint64_t,Entry> index_;
    bool memory_;
    PreparedProgram(): memory_(false) {}
public:
    explicit PreparedProgram(const std::vector<ir::BasicBlock>& blocks, bool memory=false);
    static PreparedProgram arm_reference(const cpu::DecodedInstruction& instruction);
    static void export_file(const std::vector<ir::BasicBlock>& blocks, const std::filesystem::path& path);
    static void export_memory_file(const std::vector<ir::BasicBlock>& blocks, const std::filesystem::path& path);
    static PreparedProgram load_trusted_file(const std::filesystem::path& path);
    std::size_t block_count() const noexcept { return index_.size(); }
    // The caller must validate the same guest PC, ISA, and RAM bytes before reuse.
    const Entry* single_memory_entry(std::uint32_t pc, bool thumb) const;
    RunResult run(cpu::GuestState& state, std::uint32_t exit, std::size_t budget, cpu::GuestMemory* memory=nullptr) const;
};
// Explicit exit address; no interpreter fallback. PC points to next block.
RunResult run_native_program(const std::vector<ir::BasicBlock>& blocks, cpu::GuestState& state, std::uint32_t exit, std::size_t budget);
RunResult run_native_program(const std::vector<ir::BasicBlock>& blocks, cpu::GuestState& state, std::uint32_t exit, std::size_t budget, cpu::GuestMemory& memory);
}
