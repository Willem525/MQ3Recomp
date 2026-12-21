#include "native_program.hpp"
#include "memory_operation.hpp"
#include "x64_translator.hpp"
#include <unordered_map>
#include <stdexcept>
namespace mq3::x64 {
static std::uint64_t key(std::uint32_t pc,bool thumb){return (std::uint64_t(pc)<<1)|thumb;}
PreparedProgram::PreparedProgram(const std::vector<ir::BasicBlock>& blocks, bool memory): memory_(memory) {
    for(const auto& b:blocks) {
        const bool thumb=b.isa==cpu::Isa::Thumb;
        const unsigned width=thumb?2:4;
        if(b.instructions.empty() || (b.start & (width-1)) || index_.contains(key(b.start,thumb))) throw std::runtime_error("Invalid block");
        auto pc=b.start;
        for(const auto& i:b.instructions) {
            if(i.source.isa != b.isa || i.source.address != pc || (i.source.size != width && !(thumb && i.source.kind==cpu::InstructionKind::ThumbLongBranchSuffix && i.source.size==4))) throw std::runtime_error("Noncontiguous guest block");
            pc+=i.source.size;
        }
        const auto& last=b.instructions.back().source;
        bool branch=last.kind==cpu::InstructionKind::ThumbLongBranchSuffix || (last.kind==cpu::InstructionKind::PushPop && last.load && last.immediate_value==1) || last.kind==cpu::InstructionKind::Branch || last.kind==cpu::InstructionKind::BranchLink || last.kind==cpu::InstructionKind::BranchExchange || last.kind==cpu::InstructionKind::ConditionalBranch || last.kind==cpu::InstructionKind::UnconditionalBranch || (last.kind==cpu::InstructionKind::HighRegisterOperation && last.flow==cpu::FlowKind::IndirectBranch);
        Entry e{{},{},pc,branch};
        if(memory && thumb && b.instructions.size()==1 && (last.kind==cpu::InstructionKind::SoftwareInterrupt || last.kind==cpu::InstructionKind::PushPop || last.kind==cpu::InstructionKind::LiteralLoad || last.kind==cpu::InstructionKind::ImmediateOffsetTransfer || last.kind==cpu::InstructionKind::RegisterOffsetTransfer || (last.kind==cpu::InstructionKind::DataProcessingRegister && last.opcode && (*last.opcode==2u || *last.opcode==3u || *last.opcode==4u || *last.opcode==7u)) || last.kind==cpu::InstructionKind::StackRelativeTransfer || last.kind==cpu::InstructionKind::MultipleTransfer || last.kind==cpu::InstructionKind::ThumbLongBranchSuffix)) e.memory=compile_thumb_helper(last);
        else if(memory && !thumb) e.memory=compile_memory_block(b); else e.native=compile_native_block(b);
        index_.emplace(key(b.start,thumb),std::move(e));
    }
}
PreparedProgram PreparedProgram::arm_reference(const cpu::DecodedInstruction& instruction) {
    PreparedProgram program;
    program.memory_ = true;
    auto execute = [instruction](cpu::GuestState& state, cpu::GuestMemory& memory) {
        const auto result = cpu::interpret_arm_instruction(instruction, state, memory);
        if (result.executed_instructions + result.skipped_instructions != 1u)
            throw std::runtime_error("Unsupported ARM data-processing operation in RAM");
    };
    program.index_.emplace(key(instruction.address, false),
        Entry{{}, std::move(execute), instruction.address + instruction.size, false});
    return program;
}
RunResult run_native_program(const std::vector<ir::BasicBlock>& b, cpu::GuestState& s, std::uint32_t e, std::size_t n) { return PreparedProgram(b).run(s,e,n); }
RunResult run_native_program(const std::vector<ir::BasicBlock>& b, cpu::GuestState& s, std::uint32_t e, std::size_t n, cpu::GuestMemory& m) { return PreparedProgram(b,true).run(s,e,n,&m); }
}

#include <fstream>
#include <array>
namespace mq3::x64 {
namespace {
constexpr std::array<char,8> magic{'M','Q','3','A','O','T',1,
#ifdef _WIN32
1
#else
2
#endif
};
void put(std::ostream& f, std::uint32_t v) { for(unsigned i=0;i<4;++i) f.put(static_cast<char>((v>>(8*i))&255)); }
constexpr unsigned max_blocks=65536, max_code=1048576, max_total=67108864;
}
void PreparedProgram::export_file(const std::vector<ir::BasicBlock>& blocks,const std::filesystem::path& path) {
    if(blocks.empty() || blocks.size()>max_blocks) throw std::runtime_error("Invalid block count");
    PreparedProgram validated(blocks);
    std::ofstream f(path,std::ios::binary|std::ios::trunc);
    f.write(magic.data(),magic.size()); put(f,static_cast<std::uint32_t>(blocks.size()));
    std::size_t total=0;
    for(const auto& b:blocks){ bool thumb=b.isa==cpu::Isa::Thumb; const auto& e=validated.index_.at(key(b.start,thumb)); auto code=emit_callable_block(b);
        total+=code.size(); if(code.size()>max_code || total>max_total) throw std::runtime_error("Artifact too large");
        put(f,b.start); put(f,thumb); put(f,e.next); put(f,e.branch); put(f,static_cast<std::uint32_t>(code.size()));
        f.write(reinterpret_cast<const char*>(code.data()),code.size());
    }
    f.close(); if(!f) throw std::runtime_error("Artifact write failed");
}
}

namespace mq3::x64 {
void PreparedProgram::export_memory_file(const std::vector<ir::BasicBlock>& blocks,const std::filesystem::path& path) {
    PreparedProgram validated(blocks,true);
    struct Record { unsigned pc,thumb,next,branch; std::vector<std::uint8_t> code; std::vector<unsigned> op; };
    std::vector<Record> records;
    std::unordered_map<std::uint64_t,bool> seen;
    std::size_t total=0;
    for(const auto& b:blocks) {
        bool thumb=b.isa==cpu::Isa::Thumb;
        for(const auto& i:b.instructions){
            const auto& d=i.source;
            if(!seen.emplace(key(d.address,thumb),true).second) throw std::runtime_error("Overlapping instructions");
            bool last=&i==&b.instructions.back();
            Record r{d.address,thumb,d.address+d.size,last&&validated.index_.at(key(b.start,thumb)).branch,{}, {}};
            if(thumb && (d.kind==cpu::InstructionKind::SoftwareInterrupt || d.kind==cpu::InstructionKind::PushPop || d.kind==cpu::InstructionKind::LiteralLoad || d.kind==cpu::InstructionKind::ThumbLongBranchSuffix)) throw std::runtime_error("Thumb helper not supported by artifact v2");
            if(d.mnemonic=="msr" || d.mnemonic=="mrs" || (d.kind==cpu::InstructionKind::SingleDataTransfer && d.rn==15)) throw std::runtime_error("PSR/PC-relative transfer not supported by artifact v2");
            if(d.kind==cpu::InstructionKind::SingleDataTransfer && !thumb){
                r.op={d.condition,*d.rn,*d.rd,*d.offset,unsigned(d.add_offset)|unsigned(d.pre_index)<<1|unsigned(d.load)<<2|unsigned(d.byte_transfer)<<3|unsigned(d.writeback)<<4};
            } else {
                ir::BasicBlock single; single.start=d.address; single.end=r.next; single.isa=b.isa; single.instructions={i};
                r.code=emit_callable_block(single);
            }
            total+=r.code.size(); if(r.code.size()>max_code || total>max_total || records.size()>=max_blocks) throw std::runtime_error("Artifact too large");
            records.push_back(std::move(r));
        }
    }
    if(records.empty()) throw std::runtime_error("Empty artifact");
    auto header=magic; header[6]=2;
    std::ofstream f(path,std::ios::binary|std::ios::trunc); f.write(header.data(),header.size()); put(f,static_cast<unsigned>(records.size()));
    for(const auto& r:records){put(f,r.pc);put(f,r.thumb);put(f,r.next);put(f,r.branch);put(f,static_cast<unsigned>(r.code.size()));
        if(r.op.empty()) f.write(reinterpret_cast<const char*>(r.code.data()),r.code.size()); else for(auto v:r.op) put(f,v);
    }
    f.close(); if(!f) throw std::runtime_error("Artifact write failed");
}
}
