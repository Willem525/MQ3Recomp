#include "guest_memory.hpp"
#include "rom_identity.hpp"
#include <iostream>
int main(int argc,char** argv){
 using namespace mq3::cpu;
 GuestMemory m;
 if(m.read8(0x08000000)) return 1;
 m.attach_rom({1,2,3,4,5});
 for(unsigned base:{0x08000000u,0x0a000000u,0x0c000000u}){
  auto r=m.read32(base+1); if(!r||r.value!=0x01040302u) return 2;
  if(m.read32(base+4)||m.read8(base+5)||m.write8(base,9)==MemoryError::None||m.write32(base,0)==MemoryError::None||m.write16(base,0)==MemoryError::None) return 3;
  if(!m.contains_range(base,5)||m.contains_range(base,5,true)||m.read8(base).value!=1) return 4;
 }
 if(argc==2){auto rom=mq3::GbaRom::load(argv[1]);mq3::require_target_rom(rom);m.attach_rom(rom.bytes());for(unsigned base:{0x08000000u,0x0a000000u,0x0c000000u}){auto r=m.read32(base);if(!r||r.value!=rom.reset_instruction())return 5;}std::cout<<"Verified external ROM bus\n";}
 std::cout<<"ROM bus tests passed\n";
}
