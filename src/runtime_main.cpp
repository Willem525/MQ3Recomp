#include "native_program.hpp"
#include <iostream>
int main(int argc,char** argv){
 if(argc==3 && std::string(argv[1])=="--memory") {
 try {auto p=mq3::x64::PreparedProgram::load_trusted_file(argv[2]);
 for(auto base:{0x02000000u,0x03000000u}) for(unsigned n=0;n<100;++n){
 mq3::cpu::GuestState s; mq3::cpu::GuestMemory m; s.r[0]=base+n*4;
 auto r=p.run(s,20,5,&m); auto w=m.read32(s.r[0]); auto b=m.read8(s.r[0]+4);
 if(r.reason!=mq3::x64::StopReason::Exit || r.blocks!=5 || s.r[2]!=7 || s.r[3]!=7 || !w || w.value!=7 || !b || b.value!=7) return 3;
 }
 mq3::cpu::GuestState s; mq3::cpu::GuestMemory m; s.r[0]=0x01000000u; bool rejected=false;
 try {p.run(s,20,5,&m);} catch(const std::runtime_error&){rejected=true;}
 if(!rejected || s.r[15]!=4) return 4;
 std::cout<<"200 persisted memory runs and unmapped rejection passed\n"; return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 2;}
 }
 if(argc!=2){std::cerr<<"Usage: mq3runtime trusted-local-demo.mq3aot\n";return 1;}
 try { auto p=mq3::x64::PreparedProgram::load_trusted_file(argv[1]);
 for(unsigned n=1;n<=100;++n){mq3::cpu::GuestState s; s.r[0]=n; auto r=p.run(s,8,n); if(r.reason!=mq3::x64::StopReason::Exit || r.blocks!=n || s.r[0]) return 3;}
 std::cout<<"100 standalone runtime runs passed\n";return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 2;}
}
