#include "native_block.hpp"
#include <iostream>
int main(){
 using namespace mq3;
 unsigned count=0;
 for(unsigned cond=0;cond<15;++cond) for(unsigned f=0;f<16;++f)
 for(auto word:{0x03A02007u,0x00902001u,0x00502001u,0x01500001u,0x01700001u,0x03500001u,0x03700001u})
 for(auto a:{0u,1u,0x80000000u,0xffffffffu}) {
  auto d=cpu::decode_arm(word|(cond<<28),0x08000000);
  ir::BasicBlock b; b.instructions.push_back(ir::lower(d));
  cpu::GuestState x; x.r[0]=a; x.r[1]=1; x.r[2]=99; x.cpsr=(f<<28)|0x1f; auto y=x;
  auto r=cpu::interpret_arm_block({d},y); x64::execute_native_block(b,x);
  if(r.rejected_instructions || x.r!=y.r || x.cpsr!=y.cpsr){std::cerr<<"Mismatch "<<std::hex<<d.raw<<' '<<f<<'\n';return 1;} ++count;
 }
 ir::BasicBlock block; std::vector<cpu::DecodedInstruction> decoded;
 for(auto w:{0xE3500001u,0x03A02007u,0x13A02009u,0xE3520007u,0x02833001u}) {
  decoded.push_back(cpu::decode_arm(w,0x08000000+4*static_cast<unsigned>(decoded.size())));
  block.instructions.push_back(ir::lower(decoded.back()));
 }
 for(auto a:{0u,1u}) {
  cpu::GuestState x; x.r[0]=a; auto y=x;
  auto r=cpu::interpret_arm_block(decoded,y); x64::execute_native_block(block,x);
  if(r.rejected_instructions || x.r!=y.r || x.cpsr!=y.cpsr) return 2;
 }
 std::cout<<count<<" conditional differential cases passed\n";
}
