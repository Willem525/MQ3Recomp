#include "native_memory.hpp"
#include "native_program.hpp"
#include <iostream>
#include <stdexcept>
using namespace mq3;
ir::BasicBlock block(std::initializer_list<unsigned> words) {
    ir::BasicBlock b; for(auto w:words) { b.instructions.push_back(ir::lower(cpu::decode_arm(w,b.end))); b.end+=4; } return b;
}
int main() {
    unsigned cases=0;
    for(auto base:{cpu::GuestMemory::kEwramBase,cpu::GuestMemory::kIwramBase})
    for(unsigned flags=0;flags<16;++flags)
    for(unsigned c=0;c<15;++c)
    for(unsigned form:{0x05801004u,0x05902001u,0x05C01005u,0x05D02005u,0x04801004u,0x05302004u}) {
        cpu::GuestMemory m, ref; cpu::GuestState s; s.r[0]=base+8; s.r[1]=0x12345678; s.cpsr=flags<<28;
        for(unsigned j=0;j<20;++j) { m.write8(base+j,static_cast<unsigned char>(j)); ref.write8(base+j,static_cast<unsigned char>(j)); }
        auto r=s; auto b=block({form|(c<<28)});
        auto result=cpu::interpret_arm_block({b.instructions[0].source},r,ref);
        if(result.rejected_instructions) return 1;
        x64::execute_native_block(b,s,m);
        if(s.r!=r.r || s.cpsr!=r.cpsr) return 2;
        for(unsigned j=0;j<20;++j) if(m.read8(base+j).value!=ref.read8(base+j).value) return 3;
        ++cases;
    }
    cpu::GuestMemory m; cpu::GuestState s; s.r[0]=cpu::GuestMemory::kEwramBase;
    auto b=block({0xE3A01007,0xE5801000,0xE5902000,0xE2823001});
    auto run=x64::run_native_program({b},s,16,2,m);
    if(run.reason!=x64::StopReason::Exit || s.r[3]!=8 || m.read32(s.r[0]).value!=7) return 4;
    s={}; s.r[0]=0x04000400; auto before=s;
    try { x64::execute_native_block(block({0xE4901004}),s,m); return 5; } catch(const std::runtime_error&) {}
    if(s.r!=before.r || s.cpsr!=before.cpsr) return 6;
    try { x64::execute_native_block(block({0xE3A01007,0xE7902001}),s,m); return 7; } catch(const std::runtime_error&) {}
    if(s.r!=before.r) return 8;
    std::cout<<cases<<" differential memory cases passed; mixed program and rejection passed\n";
}
