#include "ir.hpp"

#include <utility>
#include <cstdint>


namespace mq3::ir {
namespace {

void mark_read(Instruction& out, const std::optional<std::uint8_t>& reg) {
    if (reg && *reg < 16) out.registers_read |= static_cast<std::uint16_t>(1u << *reg);
}
void mark_write(Instruction& out, const std::optional<std::uint8_t>& reg) {
    if (reg && *reg < 16) out.registers_written |= static_cast<std::uint16_t>(1u << *reg);
}
void mark_list(Instruction& out, const std::optional<std::uint32_t>& list, bool write) {
    if (!list) return;
    auto& mask = write ? out.registers_written : out.registers_read;
    mask |= static_cast<std::uint16_t>(*list & 0xFFFFu);
}

MemoryWidth transfer_width(const cpu::DecodedInstruction& d) {
    if (d.kind == cpu::InstructionKind::HalfwordTransfer)
        return d.opcode && *d.opcode == 2u ? MemoryWidth::Byte : MemoryWidth::Halfword;
    if (d.kind == cpu::InstructionKind::RegisterOffsetTransfer && d.isa == cpu::Isa::Thumb) {
        if (d.opcode && (*d.opcode == 1u || *d.opcode == 5u || *d.opcode == 7u))
            return MemoryWidth::Halfword;
        return d.byte_transfer ? MemoryWidth::Byte : MemoryWidth::Word;
    }
    if (d.kind == cpu::InstructionKind::ImmediateOffsetTransfer && d.isa == cpu::Isa::Thumb &&
        (d.raw & 0xF000u) == 0x8000u) return MemoryWidth::Halfword;
    if (d.kind == cpu::InstructionKind::Swap ||
        d.kind == cpu::InstructionKind::SingleDataTransfer ||
        d.kind == cpu::InstructionKind::ImmediateOffsetTransfer ||
        d.kind == cpu::InstructionKind::RegisterOffsetTransfer ||
        d.kind == cpu::InstructionKind::LiteralLoad ||
        d.kind == cpu::InstructionKind::StackRelativeTransfer) {
        return d.byte_transfer ? MemoryWidth::Byte : MemoryWidth::Word;
    }
    if (d.kind == cpu::InstructionKind::BlockDataTransfer ||
        d.kind == cpu::InstructionKind::MultipleTransfer ||
        d.kind == cpu::InstructionKind::PushPop) return MemoryWidth::Word;
    return MemoryWidth::Unknown;
}

void describe_memory(Instruction& out, const cpu::DecodedInstruction& d) {
    const auto width = transfer_width(d);
    if (width == MemoryWidth::Unknown) return;
    out.memory.present = true;
    out.memory.load = d.load;
    out.memory.width = width;
    out.memory.sign_extend = d.signed_transfer;
    out.memory.base_register = d.rn ? static_cast<std::int16_t>(*d.rn) : -1;
    if (d.kind == cpu::InstructionKind::LiteralLoad) out.memory.base_register = 15;
    if (d.kind == cpu::InstructionKind::PushPop) out.memory.base_register = 13;
    out.memory.index_register = d.rm ? static_cast<std::int16_t>(*d.rm) : -1;
    if (d.offset) out.memory.displacement = static_cast<std::int32_t>(*d.offset);
    else if (d.immediate) out.memory.displacement = *d.immediate;
    if (d.kind == cpu::InstructionKind::PushPop && d.register_list) {
        std::uint32_t count = 0;
        for (auto bits = *d.register_list; bits; bits &= bits - 1u) ++count;
        if (d.immediate_value && *d.immediate_value) ++count;
        out.memory.displacement = static_cast<std::int32_t>(count * 4u);
    }
    out.memory.pre_index = d.pre_index;
    out.memory.add_offset = d.add_offset;
    out.memory.writeback = d.writeback || d.kind == cpu::InstructionKind::PushPop ||
                           d.kind == cpu::InstructionKind::MultipleTransfer;
}

void describe_registers_and_flags(Instruction& out, const cpu::DecodedInstruction& d) {
    // A non-AL condition consumes CPSR condition flags. Thumb conditional
    // branches also carry their condition in the same decoder field.
    out.condition = d.condition;
    out.reads_flags = d.condition != 0xEu || d.flow == cpu::FlowKind::ConditionalBranch;
    out.writes_flags = d.set_flags;

    switch (d.kind) {
    case cpu::InstructionKind::DataProcessing:
        if (d.opcode && *d.opcode >= 8 && *d.opcode <= 11) mark_read(out, d.rn);
        else if (d.opcode && *d.opcode != 13 && *d.opcode != 15) mark_read(out, d.rn);
        mark_read(out, d.rm);
        if (d.shift_by_register) mark_read(out, d.rs);
        if (d.opcode && *d.opcode >= 8 && *d.opcode <= 11) break;
        mark_write(out, d.rd);
        break;
    case cpu::InstructionKind::AddSubtract:
    case cpu::InstructionKind::DataProcessingRegister:
    case cpu::InstructionKind::ShiftImmediate:
        mark_read(out, d.rn);
        mark_read(out, d.rm);
        mark_write(out, d.rd);
        break;
    case cpu::InstructionKind::MoveCompareAddSubtractImmediate:
        if (d.opcode && (*d.opcode == 1 || *d.opcode == 2 || *d.opcode == 3)) mark_read(out, d.rd);
        if (d.opcode && *d.opcode != 1) mark_write(out, d.rd);
        break;
    case cpu::InstructionKind::HighRegisterOperation:
        mark_read(out, d.rm);
        if (d.opcode && *d.opcode == 0) mark_read(out, d.rd);
        if (d.opcode && *d.opcode != 1 && *d.opcode != 3) mark_write(out, d.rd);
        break;
    case cpu::InstructionKind::LongMultiply:
        mark_read(out, d.rm); mark_read(out, d.rs);
        if (d.accumulate) { mark_read(out, d.rd); mark_read(out, d.rn); }
        mark_write(out, d.rd); mark_write(out, d.rn);
        break;
    case cpu::InstructionKind::Multiply:
        mark_read(out, d.rm); mark_read(out, d.rs);
        if (d.accumulate) mark_read(out, d.rn);
        mark_write(out, d.rd);
        break;
    case cpu::InstructionKind::SingleDataTransfer:
    case cpu::InstructionKind::HalfwordTransfer:
    case cpu::InstructionKind::LiteralLoad:
    case cpu::InstructionKind::RegisterOffsetTransfer:
    case cpu::InstructionKind::ImmediateOffsetTransfer:
    case cpu::InstructionKind::StackRelativeTransfer:
        mark_read(out, d.rn); mark_read(out, d.rm);
        if (d.load) mark_write(out, d.rd); else mark_read(out, d.rd);
        if (d.writeback) mark_write(out, d.rn);
        break;
    case cpu::InstructionKind::BlockDataTransfer:
    case cpu::InstructionKind::MultipleTransfer:
        mark_read(out, d.rn);
        mark_list(out, d.register_list, d.load);
        if (d.writeback || d.kind == cpu::InstructionKind::MultipleTransfer) mark_write(out, d.rn);
        break;
    case cpu::InstructionKind::PushPop:
        mark_read(out, std::optional<std::uint8_t>{13});
        mark_list(out, d.register_list, d.load);
        if (d.immediate_value && *d.immediate_value) {
            if (d.load) mark_write(out, std::optional<std::uint8_t>{15});
            else mark_read(out, std::optional<std::uint8_t>{14});
        }
        mark_write(out, std::optional<std::uint8_t>{13});
        break;
    case cpu::InstructionKind::AdjustStackPointer:
        mark_read(out, d.rn); mark_write(out, d.rn);
        break;
    case cpu::InstructionKind::LoadAddress:
        mark_read(out, d.rn); mark_write(out, d.rd);
        break;
    case cpu::InstructionKind::BranchExchange:
        mark_read(out, d.rm);
        break;
    case cpu::InstructionKind::BranchLink:
    case cpu::InstructionKind::BranchLinkExchange:
        mark_write(out, std::optional<std::uint8_t>{14});
        break;
    case cpu::InstructionKind::ThumbLongBranchSuffix:
        mark_write(out, std::optional<std::uint8_t>{14});
        mark_write(out, std::optional<std::uint8_t>{15});
        break;
    default:
        break;
    }
}

} // namespace

Instruction lower(const cpu::DecodedInstruction& d) {
    Instruction out;
    out.source = d;
    out.condition = d.condition;
    out.has_side_effects = d.recognized;
    out.terminates_block = d.flow != cpu::FlowKind::None;
    if (!d.recognized) return out;

    describe_registers_and_flags(out, d);
    describe_memory(out, d);

    switch (d.flow) {
    case cpu::FlowKind::DirectBranch: out.op = Op::Branch; return out;
    case cpu::FlowKind::ConditionalBranch: out.op = Op::ConditionalBranch; return out;
    case cpu::FlowKind::Call: out.op = Op::Call; return out;
    case cpu::FlowKind::IndirectBranch: out.op = Op::BranchExchange; return out;
    case cpu::FlowKind::SoftwareInterrupt: out.op = Op::SoftwareInterrupt; return out;
    case cpu::FlowKind::None: break;
    }

    switch (d.kind) {
    case cpu::InstructionKind::DataProcessing:
    case cpu::InstructionKind::AddSubtract:
    case cpu::InstructionKind::MoveCompareAddSubtractImmediate:
    case cpu::InstructionKind::DataProcessingRegister:
    case cpu::InstructionKind::HighRegisterOperation:
        out.op = Op::IntegerAlu; break;
    case cpu::InstructionKind::ShiftImmediate:
        out.op = Op::IntegerShift; break;
    case cpu::InstructionKind::SingleDataTransfer:
    case cpu::InstructionKind::HalfwordTransfer:
    case cpu::InstructionKind::LiteralLoad:
    case cpu::InstructionKind::RegisterOffsetTransfer:
    case cpu::InstructionKind::ImmediateOffsetTransfer:
    case cpu::InstructionKind::StackRelativeTransfer:
        out.op = d.load ? Op::Load : Op::Store; break;
    case cpu::InstructionKind::BlockDataTransfer:
    case cpu::InstructionKind::MultipleTransfer:
        out.op = d.load ? Op::MultipleLoad : Op::MultipleStore; break;
    case cpu::InstructionKind::LongMultiply:
    case cpu::InstructionKind::Multiply:
        out.op = Op::Multiply; break;
    case cpu::InstructionKind::AdjustStackPointer:
        out.op = Op::StackAdjust; break;
    case cpu::InstructionKind::PushPop:
        out.op = Op::StackTransfer; break;
    case cpu::InstructionKind::LoadAddress:
        out.op = Op::AddressGeneration; break;
    default:
        out.op = Op::Other; break;
    }
    return out;
}

Program lower_block(const std::vector<cpu::DecodedInstruction>& decoded) {
    Program p;
    p.instructions.reserve(decoded.size());
    p.source_decoded_instructions = decoded.size();
    for (const auto& d : decoded) {
        auto instruction = lower(d);
        if (instruction.op == Op::Invalid) {
            ++p.rejected;
            ++p.source_unrecognized_instructions;
            p.diagnostics.emplace_back("Unrecognized source instruction retained as invalid IR");
        }
        p.instructions.push_back(std::move(instruction));
    }
    return p;
}

Program lower_analysis(const analysis::AnalysisResult& analyzed) {
    Program p;
    p.blocks.reserve(analyzed.blocks.size());
    p.edges.reserve(analyzed.edges.size());
    p.source_decoded_instructions = analyzed.decoded_instructions;
    p.source_unrecognized_instructions = analyzed.unrecognized_instructions;
    p.diagnostics = analyzed.diagnostics;

    for (const auto& source_block : analyzed.blocks) {
        BasicBlock block;
        block.start = source_block.start;
        block.end = source_block.end;
        block.isa = source_block.isa;
        block.terminated = source_block.terminated;
        block.instructions.reserve(source_block.instructions.size());
        for (const auto& decoded : source_block.instructions) {
            auto instruction = lower(decoded);
            if (instruction.op == Op::Invalid) {
                ++p.rejected;
                p.diagnostics.emplace_back(
                    "Unrecognized instruction at address " + std::to_string(decoded.address) +
                    " retained as invalid IR");
            }
            block.instructions.push_back(std::move(instruction));
        }
        p.blocks.push_back(std::move(block));
    }

    for (const auto& source_edge : analyzed.edges) {
        p.edges.push_back(Edge{source_edge.from, source_edge.to, source_edge.kind});
    }
    return p;
}

const char* op_name(Op op) noexcept {
    switch (op) {
    case Op::Invalid: return "invalid";
    case Op::IntegerAlu: return "integer-alu";
    case Op::IntegerShift: return "integer-shift";
    case Op::Load: return "load";
    case Op::Store: return "store";
    case Op::MultipleLoad: return "multiple-load";
    case Op::MultipleStore: return "multiple-store";
    case Op::Multiply: return "multiply";
    case Op::Branch: return "branch";
    case Op::ConditionalBranch: return "conditional-branch";
    case Op::Call: return "call";
    case Op::BranchExchange: return "branch-exchange";
    case Op::SoftwareInterrupt: return "software-interrupt";
    case Op::StackAdjust: return "stack-adjust";
    case Op::StackTransfer: return "stack-transfer";
    case Op::AddressGeneration: return "address-generation";
    case Op::Other: return "other";
    }
    return "invalid";
}

} // namespace mq3::ir
