#include "native_program.hpp"
#include <iostream>
#include <stdexcept>
using namespace mq3;
ir::BasicBlock block(unsigned pc, std::initializer_list<unsigned> words) {
    ir::BasicBlock b; b.start=pc;
    for(auto w:words) { b.instructions.push_back(ir::lower(cpu::decode_arm(w,pc))); pc+=4; }
    b.end=pc; return b;
}
int main(){
    // MOV r0,3; SUBS r0,r0,1; BNE back; BL 0x20; B exit
    std::vector<ir::BasicBlock> p{block(0,{0xE3A00003}),block(4,{0xE2500001,0x1AFFFFFD}),block(12,{0xEB000003}),block(32,{0xEA000006})};
    cpu::GuestState s; auto r=x64::run_native_program(p,s,64,20);
    if(r.reason!=x64::StopReason::Exit || r.blocks!=6 || s.r[0]!=0 || s.r[14]!=16 || s.r[15]!=64 || (s.cpsr>>28)!=6) return 1;
    s={}; r=x64::run_native_program(p,s,64,2); if(r.reason!=x64::StopReason::Budget || s.r[0]!=2 || s.r[15]!=4) return 2;
    s={}; s.r[15]=100; r=x64::run_native_program(p,s,64,20); if(r.reason!=x64::StopReason::MissingBlock) return 3;
    for(unsigned f=0;f<16;++f){
        s={}; s.cpsr=f<<28; s.r[14]=99;
        x64::execute_native_block(block(0,{0x0B000006}),s);
        if(s.r[15]!=((f&4)?32u:4u) || s.r[14]!=((f&4)?4u:99u) || s.cpsr!=(f<<28)) return 4;
    }
    std::cout<<"Native loop, B/BL, budget and missing block passed\n";
}
