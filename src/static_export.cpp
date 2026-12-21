#include "native_block.hpp"
#include <fstream>
#include <iostream>
using namespace mq3;
int main(int argc,char** argv){
 if(argc!=2) return 1;
 try {
 std::ofstream f(argv[1]);
#ifdef _WIN32
 f<<".code\n";
#else
 f<<".text\n";
#endif
 auto emit=[&](const char* name,unsigned pc,bool thumb,std::initializer_list<unsigned> words){
 ir::BasicBlock b; b.start=pc; b.isa=thumb?cpu::Isa::Thumb:cpu::Isa::Arm;
 for(auto w:words){b.instructions.push_back(ir::lower(thumb?cpu::decode_thumb(static_cast<std::uint16_t>(w),pc):cpu::decode_arm(w,pc)));pc+=thumb?2:4;} b.end=pc;
 auto code=x64::emit_callable_block(b);
#ifdef _WIN32
 f<<"PUBLIC "<<name<<"\n"<<name<<" PROC\n"; for(auto c:code) f<<"DB "<<unsigned(c)<<"\n"; f<<name<<" ENDP\n";
#else
 f<<".globl "<<name<<"\n.type "<<name<<",@function\n"<<name<<":\n"; for(auto c:code) f<<".byte "<<unsigned(c)<<"\n"; f<<".size "<<name<<",.-"<<name<<"\n";
#endif
 };
 emit("mq3_linked_block",0,false,{0xE2500001,0x1AFFFFFD});
 emit("mq3_call",0,false,{0xEB000006});
 emit("mq3_exit",4,false,{0xEA000011});
 emit("mq3_bx",32,false,{0xE12FFF11});
 emit("mq3_mov",64,true,{0x2003});
 emit("mq3_loop",66,true,{0x3801,0xD1FD});
 emit("mq3_return",70,true,{0x4770});
#ifdef _WIN32
 f<<"END\n";
#else
 f<<".section .note.GNU-stack,\"\",@progbits\n";
#endif
 return f?0:2;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 2;}
}
