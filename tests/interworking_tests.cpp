#include "native_program.hpp"
#include <iostream>
using namespace mq3;
ir::BasicBlock block(unsigned pc, bool thumb, std::initializer_list<unsigned> words) {
    ir::BasicBlock b; b.start=pc; b.isa=thumb?cpu::Isa::Thumb:cpu::Isa::Arm;
    for(auto w:words) { b.instructions.push_back(ir::lower(thumb?cpu::decode_thumb(static_cast<std::uint16_t>(w),pc):cpu::decode_arm(w,pc))); pc+=thumb?2:4; }
    b.end=pc; return b;
}
int main(){
    // ARM BL -> ARM BX r1 -> Thumb MOVS/SUBS/BNE loop -> BX LR -> ARM exit.
    std::vector<ir::BasicBlock> p{block(0,false,{0xEB000006}),block(4,false,{0xEA00000D}),block(32,false,{0xE12FFF11}),block(64,true,{0x2003}),block(66,true,{0x3801,0xD1FD}),block(70,true,{0x4770})};
    cpu::GuestState s; s.r[1]=65; auto r=x64::run_native_program(p,s,64+0x10,20);
    // ARM branch at 4 targets 64 (not exit), correct explicit exit below.
    if(r.reason!=x64::StopReason::MissingBlock || s.r[15]!=64 || s.r[0]!=0 || s.r[14]!=4 || (s.cpsr&32) || (s.cpsr>>28)!=6) return 1;
    p[1]=block(4,false,{0xEA000011}); s={}; s.r[1]=65;
    r=x64::run_native_program(p,s,80,20);
    if(r.reason!=x64::StopReason::Exit || r.blocks!=8 || s.r[0]!=0 || s.r[14]!=4 || s.r[15]!=80 || s.cpsr!=0x60000000) return 2;
    for(unsigned f=0;f<16;++f) for(unsigned reg=0;reg<15;++reg) for(unsigned low=0;low<4;++low){
        s={}; s.cpsr=(f<<28)|0x13; s.r[reg]=0x100+low;
        x64::execute_native_block(block(0,false,{0x012FFF10u|reg}),s);
        bool taken=f&4; unsigned pc=taken?((0x100+low)&(low&1?~1u:~3u)):4;
        if(s.r[15]!=pc || s.cpsr!=((f<<28)|0x13|(taken&&(low&1)?32:0))) return 3;
    }
    for(unsigned f=0;f<16;++f) for(unsigned imm: {0u,1u,255u}){
        s={}; s.cpsr=(f<<28)|0x33;
        x64::execute_native_block(block(0,true,{0x2000|imm}),s);
        if(s.r[0]!=imm || s.cpsr!=((f&3)<<28 | (imm==0?0x40000000u:0u)|0x33)) return 4;
    }
    // Thumb CMP/ADD/SUB immediate: independently calculated unsigned and signed flags.
    for(unsigned op=1;op<=3;++op) for(unsigned a: {0u,1u,0x7fffffffu,0x80000000u,0xffffffffu}) for(unsigned imm: {0u,1u,255u}) {
        s={}; s.cpsr=0x33; s.r[0]=a;
        x64::execute_native_block(block(0,true,{0x2000u|(op<<11)|imm}),s);
        unsigned result=op==2?a+imm:a-imm;
        bool carry=op==2?result<a:a>=imm;
        bool overflow=op==2?((~(a^imm)&(a^result))>>31):(((a^imm)&(a^result))>>31);
        unsigned flags=(result&0x80000000u)|(result==0?0x40000000u:0u)|(carry?0x20000000u:0u)|(overflow?0x10000000u:0u);
        if(s.r[0]!=(op==1?a:result) || s.cpsr!=(flags|0x33)) return 5;
    }
    s={}; s.r[1]=65; cpu::GuestMemory memory;
    r=x64::run_native_program(p,s,80,20,memory);
    if(r.reason!=x64::StopReason::Exit || s.r[0]!=0 || s.r[15]!=80 || s.cpsr!=0x60000000) return 6;
    std::cout<<"Mixed ARM/Thumb loop, BX return, 960 BX and 48 MOVS and 45 arithmetic cases passed; hybrid dispatch passed\n";
}
