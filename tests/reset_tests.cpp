#include "native_program.hpp"
#include <stdexcept>
#include <iostream>
int main(){try{
 using namespace mq3; cpu::GuestMemory m; cpu::GuestState s{}; s.cpsr=0x3f; s.r[15]=0x100; s.r[0]=31;
 const unsigned addresses[]={0x02000000,0x03000000,0x05000000,0x06000000,0x07000000,0x03007e00};
 for(auto a:addresses) if(m.write32(a,0x12345678)!=cpu::MemoryError::None) throw std::runtime_error("write");
 ir::BasicBlock b; b.start=0x100;b.end=0x102;b.isa=cpu::Isa::Thumb;b.instructions={ir::lower(cpu::decode_thumb(0xdf01,0x100))};
 x64::PreparedProgram p({b},true); auto r=p.run(s,0x102,1,&m);
 if(r.reason!=x64::StopReason::Exit||s.r[0]!=31) throw std::runtime_error("dispatch");
 for(unsigned i=0;i<6;++i){auto v=m.read32(addresses[i]);if(!v||v.value!=(i==5?0x12345678u:0u)) throw std::runtime_error("reset");}
 s.r[15]=0x100;s.r[0]=256; m.write32(addresses[0],123);bool rejected=false;try{p.run(s,0x102,1,&m);}catch(const std::runtime_error&){rejected=true;}
 if(!rejected||m.read32(addresses[0]).value!=123) throw std::runtime_error("unsupported flags");
 for(unsigned a:{0x04000060u,0x04000120u,0x040000b0u}) m.write16(a,0x1234);
 m.reset_ram(32); if(m.read16(0x04000120).value!=0 || m.read16(0x04000060).value!=0x1234 || m.read16(0x040000b0).value!=0x1234) throw std::runtime_error("selective IO");
 s.r[15]=0x100;s.r[0]=255; auto full=p.run(s,0x102,1,&m);
 if(full.reason!=x64::StopReason::Exit || m.read16(0x04000060).value || m.read16(0x040000b0).value || m.read16(0x04000000).value!=0x80 || m.read16(0x04000130).value!=0x3ff || m.read32(addresses[0]).value) throw std::runtime_error("full reset");
 std::cout<<"Selective RAM reset passed\n";
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
