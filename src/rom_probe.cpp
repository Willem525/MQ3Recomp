#include "rom_identity.hpp"
#include "gba_rom.hpp"
#include "x64_translator.hpp"
#include <iostream>
#include <stdexcept>
int main(int argc,char** argv){
 if(argc!=2){std::cerr<<"Usage: mq3_rom_probe <rom.gba>\n";return 2;}
 try {
 auto rom=mq3::GbaRom::load(argv[1]); mq3::require_target_rom(rom); std::cout<<"ROM SHA-256 verified\n";
 auto cfg=mq3::analysis::analyze_arm(rom.bytes(),0x08000000,{4096,1024});
 auto ir=mq3::ir::lower_analysis(cfg); unsigned supported=0, rejected=0;
 for(auto& b:ir.blocks){auto t=mq3::x64::translate_block(b); if(!t.rejected_instructions && t.translated_instructions==b.instructions.size() && !b.instructions.empty()) ++supported; else {++rejected;std::cout<<"Rejected block 0x"<<std::hex<<b.start<<std::dec<<'\n';for(auto& d:t.diagnostics)std::cout<<d<<'\n';}}
 std::cout<<"BMQE header accepted; supported blocks: "<<supported<<"; rejected blocks: "<<rejected<<"; unresolved branches: "<<cfg.unresolved_indirect_branches<<'\n';
 return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
