#include "native_block.hpp"
#include <iostream>
#include <stdexcept>
int main() {
    using namespace mq3;
    ir::BasicBlock block;
    block.isa=cpu::Isa::Arm;
    std::vector<cpu::DecodedInstruction> decoded;
    for(auto word : {0xE3A00005u,0xE2801007u,0xE0412000u,0xE0813002u,0xE0401001u,0xE1824003u}) {
        decoded.push_back(cpu::decode_arm(word,0x08000000u+static_cast<unsigned>(decoded.size()*4)));
        block.instructions.push_back(ir::lower(decoded.back()));
    }
    cpu::GuestState native;
    for(unsigned i=0;i<16;++i) native.r[i]=0x12345678u+i;
    native.cpsr=0xA000001Fu;
    auto reference=native;
    auto result=cpu::interpret_arm_block(decoded,reference);
    if(result.rejected_instructions || result.executed_instructions!=decoded.size()) return 1;
    x64::execute_native_block(block,native);
    if(native.r!=reference.r || native.cpsr!=reference.cpsr || native.r[1]!=0xFFFFFFF9u) return 2;
    auto before=native;
    block.instructions.push_back(ir::lower(cpu::decode_arm(0xE1B00081u,0x08000018u)));
    try { x64::execute_native_block(block,native); return 3; } catch(const std::runtime_error&) {}
    if(native.r!=before.r || native.cpsr!=before.cpsr) return 4;
    std::cout << "Native x86-64 execution matches reference registers and CPSR\n";
}
