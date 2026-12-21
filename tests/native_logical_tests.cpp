#include "native_block.hpp"
#include "x64_translator.hpp"
#include <iostream>
int main(){using namespace mq3; unsigned count=0;
for(unsigned op:{0u,1u,8u,9u,12u,13u}) for(unsigned form=0;form<4;++form) for(unsigned cond=0;cond<15;++cond) for(unsigned f=0;f<16;++f) for(auto a:{0u,0x80000000u,0xffffffffu}) {
 unsigned rd=(op==8||op==9)?0:1; unsigned rn=op==13?0:0;
 unsigned operand=form==0?1:form==1?0:form==2?0x102:0x101;
 auto word=(cond<<28)|(form?1u<<25:0)|(op<<21)|(1u<<20)|(rn<<16)|(rd<<12)|operand;
 auto d=cpu::decode_arm(word,0x08000000); ir::BasicBlock b; b.instructions.push_back(ir::lower(d));
 cpu::GuestState x; x.r[0]=a;x.r[1]=0x80000001;x.cpsr=(f<<28)|0x1234567; auto y=x;
 auto ref=cpu::interpret_arm_block({d},y); if(ref.rejected_instructions) return 1;
 x64::execute_native_block(b,x); if(x.r!=y.r||x.cpsr!=y.cpsr){std::cerr<<std::hex<<word<<' '<<x.cpsr<<' '<<y.cpsr<<'\n';return 2;} ++count;
}
for(unsigned rn=8;rn<16;++rn) for(unsigned f=0;f<16;++f){
 auto d=cpu::decode_arm(0xE3300001u|(rn<<16),0x08000000); ir::BasicBlock b; b.instructions.push_back(ir::lower(d));
 cpu::GuestState x; x.r[rn]=1; x.cpsr=(f<<28)|0x1234567; auto y=x;
 if(rn==15) { y.cpsr=(y.cpsr&0x3fffffffu); } else {auto ref=cpu::interpret_arm_block({d},y);if(ref.rejected_instructions)return 3;}
 x64::execute_native_block(b,x); if(x.r!=y.r||x.cpsr!=y.cpsr)return 4; ++count;
} for(auto word:{0xE129F000u,0xE321F013u,0xE10F0000u,0xE14F0000u}) { auto d=cpu::decode_arm(word,0x08000000); ir::BasicBlock b; b.instructions.push_back(ir::lower(d)); if(d.recognized || !x64::translate_block(b).rejected_instructions) return 5; }
std::cout<<count<<" logical cases passed (17392 differential, 16 PC expected); PSR transfers rejected\n";}
