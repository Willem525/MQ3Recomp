#include "native_program.hpp"
#include <iostream>
int main(int argc,char** argv) {
 if(argc==3 && std::string(argv[1])=="--memory") {
 try { mq3::ir::BasicBlock b; b.start=0; b.end=20; b.isa=mq3::cpu::Isa::Arm;
 unsigned words[]={0xE3A01007,0xE5801000,0xE5902000,0xE5C01004,0xE5D03004};
 for(unsigned i=0;i<5;++i) b.instructions.push_back(mq3::ir::lower(mq3::cpu::decode_arm(words[i],i*4)));
 mq3::x64::PreparedProgram::export_memory_file({b},argv[2]); return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 2;}
 }
 if(argc!=2){std::cerr<<"Usage: mq3compiler output.mq3aot (synthetic demo)\n";return 1;}
 try { mq3::ir::BasicBlock b; b.start=0; b.end=8; b.isa=mq3::cpu::Isa::Arm;
 b.instructions={mq3::ir::lower(mq3::cpu::decode_arm(0xE2500001,0)),mq3::ir::lower(mq3::cpu::decode_arm(0x1AFFFFFD,4))};
 mq3::x64::PreparedProgram::export_file({b},argv[1]); return 0;
 } catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 2;}
}
