#include "native_program.hpp"
#include <iostream>
#include <fstream>
using namespace mq3;
int main(int argc,char** argv){
 if(argc!=3) return 1;
 if(std::string(argv[1])=="export"){
  ir::BasicBlock b; b.start=0; b.isa=cpu::Isa::Arm; b.end=8;
  b.instructions={ir::lower(cpu::decode_arm(0xE2500001,0)),ir::lower(cpu::decode_arm(0x1AFFFFFD,4))};
  x64::PreparedProgram::export_file({b},argv[2]); return 0;
 }
 auto p=x64::PreparedProgram::load_trusted_file(argv[2]);
 for(unsigned n=1;n<=100;++n){cpu::GuestState s; s.r[0]=n; auto r=p.run(s,8,n); if(r.reason!=x64::StopReason::Exit || r.blocks!=n || s.r[0]) return 2;}
 std::cout<<"100 persisted native loop runs passed\n";
 auto bad=std::string(argv[2])+".bad"; {std::ofstream f(bad); f<<"invalid";}
 try { auto q=x64::PreparedProgram::load_trusted_file(bad); return 3; } catch(const std::runtime_error&) {} std::filesystem::remove(bad);
}
