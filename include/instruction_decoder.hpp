#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace mq3::cpu {

enum class Isa { Arm, Thumb };

enum class InstructionKind {
    Branch, BranchLink, BranchExchange, BranchLinkExchange,
    DataProcessing, SingleDataTransfer, BlockDataTransfer,
    Multiply, LongMultiply, Swap, HalfwordTransfer, SoftwareInterrupt,
    ShiftImmediate, AddSubtract, MoveCompareAddSubtractImmediate,
    DataProcessingRegister, HighRegisterOperation,
    LiteralLoad, RegisterOffsetTransfer, ImmediateOffsetTransfer,
    StackRelativeTransfer, LoadAddress, AdjustStackPointer,
    PushPop, MultipleTransfer, ConditionalBranch, UnconditionalBranch,
    ThumbLongBranchPrefix, ThumbLongBranchSuffix,
    Undefined, Unrecognized
};

enum class FlowKind { None, DirectBranch, ConditionalBranch, Call, IndirectBranch, SoftwareInterrupt };
enum class ShiftType : std::uint8_t { Lsl, Lsr, Asr, Ror, Rrx, None };

struct DecodedInstruction {
    Isa isa{Isa::Arm};
    InstructionKind kind{InstructionKind::Unrecognized};
    FlowKind flow{FlowKind::None};
    std::uint32_t address{};
    std::uint32_t raw{};
    std::uint8_t size{4};
    std::uint8_t condition{0xE}; // ARM condition code; 0xE = AL

    // Common register/operation fields. Absent fields are not encoded by the instruction.
    std::optional<std::uint8_t> opcode;
    std::optional<std::uint8_t> rd, rn, rm, rs;
    std::optional<std::uint32_t> immediate_value;
    std::optional<std::uint32_t> offset;
    std::optional<std::uint32_t> register_list;
    std::optional<std::uint32_t> target;
    std::optional<std::int32_t> immediate;
    std::optional<std::uint8_t> shift_amount;
    ShiftType shift_type{ShiftType::None};

    bool immediate_operand{false};
    bool set_flags{false};
    bool accumulate{false};
    bool shift_by_register{false};
    bool pre_index{true};
    bool add_offset{true};
    bool writeback{false};
    bool load{false};
    bool byte_transfer{false};
    bool halfword_transfer{false};
    bool signed_transfer{false};

    std::string_view mnemonic{"unknown"};
    bool recognized{false};
};

// ARM state instruction at address. ARM B/BL use architectural PC = address + 8.
DecodedInstruction decode_arm(std::uint32_t instruction, std::uint32_t address);

// Thumb instruction at address. Supply the following halfword for a 32-bit BL pair.
// Thumb PC-relative branches use architectural PC = address + 4.
DecodedInstruction decode_thumb(std::uint16_t first, std::uint32_t address,
                                std::optional<std::uint16_t> second = std::nullopt);

std::string_view kind_name(InstructionKind kind) noexcept;
std::string_view shift_name(ShiftType type) noexcept;

} // namespace mq3::cpu
