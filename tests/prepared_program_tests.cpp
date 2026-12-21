#include "native_program.hpp"
#include <iostream>
#include <stdexcept>
using namespace mq3;
static ir::BasicBlock block(unsigned pc, bool thumb, std::initializer_list<unsigned> words) {
    ir::BasicBlock b; b.start=pc; b.isa=thumb?cpu::Isa::Thumb:cpu::Isa::Arm;
    for(auto w:words) { b.instructions.push_back(ir::lower(thumb?cpu::decode_thumb(static_cast<std::uint16_t>(w),pc):cpu::decode_arm(w,pc))); pc+=thumb?2:4; }
    b.end=pc; return b;
}
int main(){
    std::vector<ir::BasicBlock> p{block(0,false,{0xE2500001,0x1AFFFFFD}),block(0,true,{0x3801,0xD1FD})};
    x64::PreparedProgram prepared(p); p.clear();
    if(prepared.block_count()!=2) return 1;
    for(unsigned mode: {0u,32u}) for(unsigned n=1;n<=100;++n){
        cpu::GuestState s; s.cpsr=mode; s.r[0]=n;
        auto r=prepared.run(s,mode?4:8, n-1);
        if(r.reason!=x64::StopReason::Budget || s.r[0]!=1) return 2;
        r=prepared.run(s,mode?4:8,1);
        if(r.reason!=x64::StopReason::Exit || s.r[0]!=0 || r.blocks!=1) return 3;
    }
    x64::PreparedProgram hybrid({block(0,false,{0xE3A01007,0xE5801000,0xE5902000})},true);
    for(unsigned addr:{0x02000000u,0x03000000u}) { cpu::GuestMemory m; cpu::GuestState s; s.r[0]=addr; auto r=hybrid.run(s,12,1,&m); if(r.reason!=x64::StopReason::Exit || s.r[2]!=7 || m.read32(addr).value!=7) return 4; }
    try { x64::PreparedProgram bad({block(0,false,{0xE3A00001}),block(0,false,{0xE3A00002})}); return 5; } catch(const std::runtime_error&) {}
    try { cpu::GuestState s; hybrid.run(s,12,1); return 6; } catch(const std::runtime_error&) {}
    std::cout<<"200 reusable ARM/Thumb runs, hybrid reuse and rejection passed\n";
}
