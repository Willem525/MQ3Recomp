#include "memory_operation.hpp"
#include "psr.hpp"
#include "x64_translator.hpp"
#include <array>
#include <bit>
#include <stdexcept>
#include <sstream>
namespace mq3::x64 {
namespace {
bool psr(const ir::Instruction& i) { return i.source.mnemonic=="msr" || i.source.mnemonic=="mrs"; }
bool transfer(const ir::Instruction& i) { return i.source.kind == cpu::InstructionKind::SingleDataTransfer; }
void decompress_lz77(cpu::GuestMemory& memory, std::uint32_t source,
                     std::uint32_t destination, bool halfword) {
    // SWI 11h/12h validate the post-header source against the BIOS bus-region mask.
    constexpr auto region_mask = 0x0E000000u;
    const auto input = source + 4u;
    if ((input & region_mask) == 0u) return;
    const auto header = memory.read32(source);
    // SWI 0x11/0x12 use the upper 24 bits for length and ignore the low byte.
    if ((source & 3u) || !header) {
        std::ostringstream detail;
        detail << "Invalid BIOS LZ77 header (source=0x" << std::hex << source
               << ", destination=0x" << destination << ", header=";
        if (header) detail << "0x" << header.value;
        else detail << "unmapped";
        detail << ", write=" << (halfword ? "VRAM/16" : "WRAM/8") << ')';
        throw std::runtime_error(detail.str());
    }
    const auto size = header.value >> 8u;
    if (size == 0u || ((input + size) & region_mask) == 0u) return;
    const auto span = size + (halfword ? size & 1u : 0u);
    const auto region = destination >> 24u;
    if ((region != 2u && region != 3u && !(halfword && region == 6u)) ||
        (halfword && (destination & 1u)) ||
        !memory.contains_range(destination, span, true))
        throw std::runtime_error("Invalid BIOS LZ77 destination");

    auto cursor = std::uint64_t(source) + 4u;
    const auto next_byte = [&]() {
        if (cursor > 0xFFFFFFFFu) throw std::runtime_error("BIOS LZ77 source overflow");
        const auto value = memory.read8(static_cast<std::uint32_t>(cursor++));
        if (!value) throw std::runtime_error("Truncated BIOS LZ77 data");
        return value.value;
    };
    std::vector<std::uint8_t> output;
    output.reserve(size);
    while (output.size() < size) {
        const auto flags = next_byte();
        for (unsigned mask = 0x80u; mask && output.size() < size; mask >>= 1u) {
            if (!(flags & mask)) {
                output.push_back(next_byte());
                continue;
            }
            const auto high = next_byte();
            const auto low = next_byte();
            const unsigned distance = ((unsigned(high & 15u) << 8u) | low) + 1u;
            const unsigned length = (high >> 4u) + 3u;
            if (distance > output.size()) throw std::runtime_error("Invalid BIOS LZ77 back-reference");
            for (unsigned k = 0; k < length && output.size() < size; ++k)
                output.push_back(output[output.size() - distance]);
        }
    }
    if (halfword) {
        if (size & 1u) output.push_back(0u);
        for (unsigned i = 0; i < span; i += 2u)
            memory.write16(destination + i, static_cast<std::uint16_t>(
                output[i] | (unsigned(output[i + 1u]) << 8u)));
    } else {
        for (unsigned i = 0; i < size; ++i) memory.write8(destination + i, output[i]);
    }
}

bool arm_reference_operation(const cpu::DecodedInstruction& d) {
    using K = cpu::InstructionKind;
    return d.kind == K::Multiply || d.kind == K::LongMultiply || d.kind == K::HalfwordTransfer ||
           (d.kind == K::BlockDataTransfer && !(d.register_list.value_or(0u) & 0x8000u));
}
ir::BasicBlock single(const ir::Instruction& i) {
    ir::BasicBlock b; b.start=i.source.address; b.end=b.start+4; b.instructions.push_back(i); return b;
}
}
void validate_memory_block(const ir::BasicBlock& b) {
    if(b.isa!=cpu::Isa::Arm || b.instructions.empty()) throw std::runtime_error("Invalid ARM block");
    auto pc=b.start;
    for(const auto& i:b.instructions) {
        const auto& d=i.source;
        if(d.isa!=cpu::Isa::Arm || d.address!=pc || d.size!=4 || (pc&3)) throw std::runtime_error("Invalid instruction layout");
        pc+=4;
        if(psr(i)) {
            if(d.condition>14) throw std::runtime_error("Invalid PSR condition");
        } else if(transfer(i)) {
            if(!d.recognized || d.condition>14 || !d.rn || !d.rd || (*d.rn==15 && (!d.load || !d.pre_index || d.writeback)) || *d.rd>=15 || !d.offset || d.rm || (!d.pre_index && (d.raw & (1u<<21))) || (d.writeback && d.rn==d.rd)) throw std::runtime_error("Unsupported memory transfer");
        } else if (!arm_reference_operation(d)) {
            if((d.kind==cpu::InstructionKind::Branch || d.kind==cpu::InstructionKind::BranchLink || d.kind==cpu::InstructionKind::BranchExchange) && &i!=&b.instructions.back()) throw std::runtime_error("Nonterminal branch");
            auto t=translate_block(single(i));
            if(t.rejected_instructions || t.translated_instructions!=1) throw std::runtime_error("Unsupported native instruction");
        }
    }
}
MemoryEntry compile_memory_block(const ir::BasicBlock& b) {
    validate_memory_block(b);
    std::vector<NativeEntry> entries;
    for(const auto& i:b.instructions) entries.push_back((transfer(i)||psr(i)||arm_reference_operation(i.source))?NativeEntry{}:compile_native_block(single(i)));
    return [b, entries=std::move(entries)](cpu::GuestState& s, cpu::GuestMemory& m) {
    if(s.cpsr&32u) throw std::runtime_error("ARM state required");
    for(std::size_t j=0;j<b.instructions.size();++j) {
        const auto& d=b.instructions[j].source;
        if(entries[j]) { entries[j](s); continue; }
        if (arm_reference_operation(d)) {
            const auto result = cpu::interpret_arm_instruction(d, s, m);
            if (result.rejected_instructions || result.executed_instructions + result.skipped_instructions != 1u)
                throw std::runtime_error("ARM reference operation failed");
            continue;
        }
        if(psr(b.instructions[j])) { cpu::execute_psr(s,d.raw); continue; }
        if(*d.rn==15) {
            auto old=s.r[15]; s.r[15]=d.address+8;
            try { bind_memory_operation({d.condition,15,*d.rd,*d.offset,unsigned(d.add_offset)|2u|4u|unsigned(d.byte_transfer)<<3})(s,m); } catch(...) {s.r[15]=old;throw;}
            s.r[15]=old; continue;
        }
        bind_memory_operation({d.condition,*d.rn,*d.rd,*d.offset,
            unsigned(d.add_offset)|unsigned(d.pre_index)<<1|unsigned(d.load)<<2|unsigned(d.byte_transfer)<<3|unsigned(d.writeback)<<4})(s,m);
    }
    };
}
void execute_native_block(const ir::BasicBlock& b, cpu::GuestState& s, cpu::GuestMemory& m) { compile_memory_block(b)(s,m); }
}

namespace mq3::x64 {
MemoryEntry compile_thumb_helper(const cpu::DecodedInstruction& d) {
    using K=cpu::InstructionKind;
    if(d.isa!=cpu::Isa::Thumb || !d.recognized || (d.address&1)) throw std::runtime_error("Invalid Thumb helper");
    if (d.kind == K::SoftwareInterrupt && d.size == 2u &&
        (d.raw == 0xDF11u || d.raw == 0xDF12u)) {
        return [halfword=d.raw == 0xDF12u](cpu::GuestState& state, cpu::GuestMemory& memory) {
            if (!(state.cpsr & 32u)) throw std::runtime_error("Thumb state required");
            decompress_lz77(memory, state.r[0], state.r[1], halfword);
            memory.complete_bios_swi();
        };
    }
    if (d.kind == K::SoftwareInterrupt && d.raw == 0xDF05u && d.size == 2u) {
        return [](cpu::GuestState& state, cpu::GuestMemory& memory) {
            if (!(state.cpsr & 32u)) throw std::runtime_error("Thumb state required");
            if (!memory.wait_for_vblank()) throw std::runtime_error("VBlank interrupt disabled");
        };
    }
    if(d.kind==K::SoftwareInterrupt && d.raw==0xdf01 && d.size==2) {
        return [](cpu::GuestState& s,cpu::GuestMemory& m){
            if(!(s.cpsr&32)) throw std::runtime_error("Thumb state required");
            if(s.r[0]&~255u) throw std::runtime_error("RegisterRamReset flags outside supported byte");
            m.reset_ram(s.r[0]);
            m.complete_bios_swi();
        };
    }
    if (d.kind == K::SoftwareInterrupt && d.size == 2 &&
        (d.raw == 0xDF0Bu || d.raw == 0xDF0Cu)) {
        return [fast=d.raw == 0xDF0Cu](cpu::GuestState& state, cpu::GuestMemory& memory) {
            if (!(state.cpsr & 32u)) throw std::runtime_error("Thumb state required");
            const auto control = state.r[2];
            const bool fill = (control & (1u << 24u)) != 0u;
            const bool word = fast || (control & (1u << 26u)) != 0u;
            const unsigned width = word ? 4u : 2u;
            const auto raw_source = state.r[0];
            const auto raw_destination = state.r[1];
            auto count = control & 0x1FFFFFu;
            // The BIOS checks the start and nominal source end before any bus access.
            constexpr auto region_mask = 0x0E000000u;
            if (count == 0u || (raw_source & region_mask) == 0u ||
                ((raw_source + count * 4u) & region_mask) == 0u) {
                memory.complete_bios_swi();
                return;
            }
            if (fast) count = (count + 7u) & ~7u;
            const auto length = count * width;
            // Word transfers use block instructions. Halfword reads retain bus
            // behavior on odd addresses, while writes discard the low bit.
            const auto source = word && !(fast && fill) ? raw_source & ~3u : raw_source;
            const auto destination = raw_destination & ~(width - 1u);
            if (!fill && (source & (width - 1u)) == 0u &&
                memory.copy_linear(source, destination, length)) {
                memory.complete_bios_swi();
                return;
            }
            // Stores into the BIOS/unused area below EWRAM have no destination.
            const bool discarded = std::uint64_t(destination) + length <= 0x02000000u;
            if (!memory.contains_range(source & ~(width - 1u), fill ? width : length) ||
                (!discarded && !memory.contains_range(destination, length, true))) {
                std::ostringstream detail;
                detail << "Invalid BIOS copy range (SWI=0x" << std::hex << (fast ? 0x0Cu : 0x0Bu)
                       << ", source=0x" << raw_source << ", destination=0x" << raw_destination
                       << ", control=0x" << control << ", LR=0x" << state.r[14] << ')';
                throw std::runtime_error(detail.str());
            }

            if (discarded) {
                memory.complete_bios_swi();
                return;
            }

            if (fast && !fill) {
                for (unsigned offset = 0; offset < length; offset += 32u) {
                    std::array<std::uint32_t, 8> words{};
                    for (unsigned i = 0; i < words.size(); ++i)
                        words[i] = memory.read32(source + offset + i * 4u).value;
                    for (unsigned i = 0; i < words.size(); ++i)
                        memory.write32(destination + offset + i * 4u, words[i]);
                }
            } else if (word) {
                const auto fixed = fill ? memory.read32(source).value : 0u;
                for (unsigned offset = 0; offset < length; offset += width) {
                    const auto value = fill ? fixed : memory.read32(source + offset).value;
                    memory.write32(destination + offset, value);
                }
            } else {
                const auto fixed = fill ? memory.read16(source).value : std::uint16_t{0};
                for (unsigned offset = 0; offset < length; offset += width) {
                    const auto value = fill ? fixed : memory.read16(source + offset).value;
                    memory.write16(destination + offset, value);
                }
            }
            memory.complete_bios_swi();
        };
    }
    if(d.kind==K::LiteralLoad && d.rd && *d.rd<8 && d.target && d.size==2) {
        return [rd=*d.rd,addr=*d.target](cpu::GuestState& s,cpu::GuestMemory& m){
            if(!(s.cpsr&32)) throw std::runtime_error("Thumb state required");
            auto v=m.read32(addr); if(!v) throw std::runtime_error("Unmapped literal"); s.r[rd]=v.value;
        };
    }
    if (d.kind == K::MultipleTransfer && d.size == 2 && d.rn && *d.rn < 8u &&
        d.register_list && *d.register_list != 0u && *d.register_list <= 0xFFu &&
        (*d.register_list & (1u << *d.rn)) == 0u) {
        return [rn=*d.rn, list=*d.register_list, load=d.load]
               (cpu::GuestState& state, cpu::GuestMemory& memory) {
            if (!(state.cpsr & 32u)) throw std::runtime_error("Thumb state required");
            const auto base = state.r[rn];
            const auto start = base & ~3u;
            const auto length = static_cast<unsigned>(std::popcount(list)) * 4u;
            if (!memory.contains_range(start, length, !load))
                throw std::runtime_error("Invalid Thumb multiple-transfer range");

            auto address = start;
            for (unsigned reg = 0; reg < 8u; ++reg) {
                if ((list & (1u << reg)) == 0u) continue;
                if (load) state.r[reg] = memory.read32(address).value;
                else memory.write32(address, state.r[reg]);
                address += 4u;
            }
            state.r[rn] = base + length;
        };
    }
    if (d.kind == K::DataProcessingRegister && d.size == 2u && d.rd && *d.rd < 8u &&
        d.rm && *d.rm < 8u && d.opcode &&
        (*d.opcode == 2u || *d.opcode == 3u || *d.opcode == 4u || *d.opcode == 7u)) {
        return [rd=*d.rd, rm=*d.rm, op=*d.opcode](cpu::GuestState& s, cpu::GuestMemory&) {
            if (!(s.cpsr & 32u)) throw std::runtime_error("Thumb state required");
            const auto value = s.r[rd];
            const auto n = s.r[rm] & 255u;
            auto result = value;
            auto carry = (s.cpsr >> 29u) & 1u;
            if (n != 0u) {
                switch (op) {
                case 2:
                    result = n < 32u ? value << n : 0u;
                    carry = n <= 32u ? (value >> (32u - n)) & 1u : 0u;
                    break;
                case 3:
                    result = n < 32u ? value >> n : 0u;
                    carry = n <= 32u ? (value >> (n - 1u)) & 1u : 0u;
                    break;
                case 4: {
                    const auto shift = n < 32u ? n : 32u;
                    result = static_cast<std::uint32_t>(static_cast<std::int32_t>(value) >> (shift < 32u ? shift : 31u));
                    carry = (value >> (shift - 1u)) & 1u;
                    break;
                }
                case 7:
                    result = std::rotr(value, static_cast<int>(n));
                    carry = result >> 31u;
                    break;
                }
            }
            s.r[rd] = result;
            s.cpsr = (s.cpsr & 0x1FFFFFFFu) | (result & 0x80000000u) |
                     (result == 0u ? 0x40000000u : 0u) | (carry << 29u);
        };
    }
    if (d.kind == K::RegisterOffsetTransfer && d.size == 2) {
        return [instruction=std::vector<cpu::DecodedInstruction>{d}]
               (cpu::GuestState& state, cpu::GuestMemory& memory) {
            if (!(state.cpsr & 32u)) throw std::runtime_error("Thumb state required");
            const auto result = cpu::interpret_arm_block(instruction, state, memory);
            if (result.executed_instructions != 1u)
                throw std::runtime_error("Thumb register-offset transfer failed");
        };
    }
    if (d.kind == K::StackRelativeTransfer && d.size == 2 && d.rn == 13u &&
        d.rd && *d.rd < 8u && d.offset) {
        return bind_memory_operation({14u, 13u, *d.rd, *d.offset,
            3u | (unsigned(d.load) << 2u)}, cpu::Isa::Thumb);
    }
    if (d.kind == K::ImmediateOffsetTransfer && d.size == 2 && d.rn && *d.rn < 8 &&
        d.rd && *d.rd < 8 && d.offset) {
        return [rn=*d.rn, rd=*d.rd, offset=*d.offset, load=d.load,
                halfword=d.halfword_transfer,
                operation=bind_memory_operation({14u, *d.rn, *d.rd, *d.offset,
                    3u | (unsigned(d.load) << 2u) | (unsigned(d.byte_transfer) << 3u)}, cpu::Isa::Thumb)]
               (cpu::GuestState& state, cpu::GuestMemory& memory) {
            if (!(state.cpsr & 32u)) throw std::runtime_error("Thumb state required");
            if (!halfword) {
                operation(state, memory);
                return;
            }
            const auto address = state.r[rn] + offset;
            if (load) {
                const auto value = memory.read16(address);
                if (value) state.r[rd] = value.value;
                else {
                    const auto bus = thumb_rom_open_bus(memory, state.r[15], address);
                    if (!bus) throw std::runtime_error("Unmapped Thumb halfword load");
                    state.r[rd] = std::rotr(static_cast<std::uint16_t>(*bus), int((address & 1u) * 8u));
                }
            } else if (memory.write16(address, static_cast<std::uint16_t>(state.r[rd])) !=
                       cpu::MemoryError::None) {
                throw std::runtime_error("Unmapped Thumb halfword store");
            }
        };
    }
    if(d.kind==K::ThumbLongBranchSuffix && d.size==4 && d.target && !(*d.target&1)) {
        return [target=*d.target,ret=(d.address+4)|1u](cpu::GuestState& s,cpu::GuestMemory&){
            if(!(s.cpsr&32)) throw std::runtime_error("Thumb state required"); s.r[14]=ret; s.r[15]=target;
        };
    }
    if(d.kind!=K::PushPop || d.size!=2 || !d.register_list || !d.immediate_value || *d.register_list>255 || *d.immediate_value>1) throw std::runtime_error("Unsupported Thumb helper");
    std::vector<unsigned> regs;
    for(unsigned i=0;i<8;++i) if(*d.register_list&(1u<<i)) regs.push_back(i);
    if(*d.immediate_value) regs.push_back(d.load?15:14);
    if(regs.empty()) throw std::runtime_error("Empty stack transfer");
    return [regs,load=d.load](cpu::GuestState& s,cpu::GuestMemory& m){
        if(!(s.cpsr&32)) throw std::runtime_error("Thumb state required");
        auto sp=s.r[13], n=static_cast<unsigned>(regs.size()*4), start=load?sp:sp-n;
        if((sp&3)||(!load&&sp<n)||(load&&sp>0xffffffffu-n)||!m.contains_range(start,n,!load)) throw std::runtime_error("Invalid stack range");
        auto a=start;
        for(auto r:regs){if(load){auto v=m.read32(a).value; s.r[r]=r==15?v&~1u:v;}else m.write32(a,s.r[r]);a+=4;}
        s.r[13]=load?sp+n:start;
    };
}
}
