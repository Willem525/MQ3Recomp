#include "memory_operation.hpp"
#include <stdexcept>
#include <bit>
namespace mq3::x64 {
namespace {
bool passes(unsigned c, unsigned cpsr) {
    bool n=cpsr>>31, z=(cpsr>>30)&1, carry=(cpsr>>29)&1, v=(cpsr>>28)&1;
    const bool p[]{z,!z,carry,!carry,n,!n,v,!v,carry&&!z,!carry||z,n==v,n!=v,!z&&n==v,z||n!=v,true};
    return p[c];
}
}
std::optional<std::uint32_t> thumb_rom_open_bus(const cpu::GuestMemory& memory,
                                               std::uint32_t pc, std::uint32_t address) noexcept {
    const bool unused = (address >= 0x4000u && address < 0x02000000u) ||
                        address >= 0x10000000u;
    if (!unused || pc < 0x08000000u || pc >= 0x0DFFFFFCu) return std::nullopt;
    const auto prefetched = memory.read16(pc + 4u);
    if (!prefetched) return std::nullopt;
    const auto halfword = std::uint32_t(prefetched.value);
    return halfword | (halfword << 16u);
}

MemoryEntry bind_memory_operation(MemoryOperation o, cpu::Isa isa) {
    if(o.condition>14 || o.rn>15 || (o.rn==15 && ((o.flags&22)!=6)) || o.rd>=15 || o.offset>4095 || o.flags>31 || ((o.flags&16)&&o.rn==o.rd) || (!(o.flags&2)&&!(o.flags&16))) throw std::runtime_error("Invalid memory operation");
    return [o, isa](cpu::GuestState& s,cpu::GuestMemory& m){
        if (((s.cpsr & 32u) != 0u) != (isa == cpu::Isa::Thumb))
            throw std::runtime_error("Memory operation ISA mismatch");
        if(!passes(o.condition,s.cpsr)) return;
        auto base=s.r[o.rn], adjusted=(o.flags&1)?base+o.offset:base-o.offset;
        auto addr=(o.flags&2)?adjusted:base;
        if(o.flags&4){
            if (o.flags & 8u) {
                const auto value = m.read8(addr);
                if (value) s.r[o.rd] = value.value;
                else {
                    const auto bus = isa == cpu::Isa::Thumb ? thumb_rom_open_bus(m, s.r[15], addr) : std::nullopt;
                    if (!bus) throw std::runtime_error("Unmapped byte load");
                    s.r[o.rd] = (*bus >> ((addr & 3u) * 8u)) & 0xFFu;
                }
            } else {
                const auto value = m.read32(addr);
                if (value) s.r[o.rd] = value.value;
                else {
                    const auto bus = isa == cpu::Isa::Thumb ? thumb_rom_open_bus(m, s.r[15], addr) : std::nullopt;
                    if (!bus) throw std::runtime_error("Unmapped word load");
                    s.r[o.rd] = std::rotr(*bus, int((addr & 3u) * 8u));
                }
            }
        } else {
            auto e=(o.flags&8)?m.write8(addr,static_cast<std::uint8_t>(s.r[o.rd])):m.write32(addr,s.r[o.rd]);
            if(e!=cpu::MemoryError::None) throw std::runtime_error("Unmapped store");
        }
        if(o.flags&16) s.r[o.rn]=adjusted;
    };
}
}
