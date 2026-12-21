#include "native_program.hpp"
#include "memory_operation.hpp"
#include <stdexcept>
namespace mq3::x64 {
static std::uint64_t key(std::uint32_t pc,bool thumb){return (std::uint64_t(pc)<<1)|thumb;}
const PreparedProgram::Entry* PreparedProgram::single_memory_entry(std::uint32_t pc, bool thumb) const {
    if (!memory_ || index_.size() != 1u) return nullptr;
    const auto& [block_key, entry] = *index_.begin();
    return block_key == key(pc, thumb) ? &entry : nullptr;
}
RunResult PreparedProgram::run(cpu::GuestState& state, std::uint32_t exit, std::size_t budget, cpu::GuestMemory* memory) const {
    if(memory_ != (memory!=nullptr)) throw std::runtime_error("Prepared program memory mode mismatch");
    std::size_t count=0;
    for(;;) {
        if(state.r[15]==exit) return {StopReason::Exit,count};
        if(count==budget) return {StopReason::Budget,count};
        auto it=index_.find(key(state.r[15],(state.cpsr&32u)!=0));
        if(it==index_.end()) return {StopReason::MissingBlock,count};
        it->second.execute(state, memory);
        ++count;
    }
}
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
std::uint32_t get(std::istream& f) { std::uint32_t v=0; for(unsigned i=0;i<4;++i){int c=f.get(); if(c==EOF) throw std::runtime_error("Truncated artifact"); v|=std::uint32_t(c)<<(8*i);} return v; }
constexpr unsigned max_blocks=65536, max_code=1048576, max_total=67108864;
}
PreparedProgram PreparedProgram::load_trusted_file(const std::filesystem::path& path){
    std::ifstream f(path,std::ios::binary); std::array<char,8> header{}; f.read(header.data(),header.size());
    bool memory=header[6]==2; if(memory) header[6]=1;
    if(header!=magic) throw std::runtime_error("Artifact version/ABI mismatch");
    auto count=get(f); if(!count || count>max_blocks) throw std::runtime_error("Invalid block count");
    PreparedProgram p; p.memory_=memory; std::size_t total=0;
    for(unsigned i=0;i<count;++i){auto pc=get(f),thumb=get(f),next=get(f),branch=get(f),n=get(f); total+=n;
        if(thumb>1 || branch>1 || (!n&&!memory) || n>max_code || total>max_total || (pc&(thumb?1u:3u)) || (next&(thumb?1u:3u)) || p.index_.contains(key(pc,thumb))) throw std::runtime_error("Invalid artifact entry");
        if(!n){
            if(thumb || branch || next!=pc+4) throw std::runtime_error("Invalid memory entry");
            MemoryOperation op{get(f),get(f),get(f),get(f),get(f)};
            p.index_.emplace(key(pc,thumb),Entry{{},bind_memory_operation(op),next,false}); continue;
        }
        std::vector<std::uint8_t> code(n); if(!f.read(reinterpret_cast<char*>(code.data()),n)) throw std::runtime_error("Truncated code");
        p.index_.emplace(key(pc,thumb),Entry{load_trusted_code(code),{},next,branch!=0});
    }
    if(f.peek()!=EOF) throw std::runtime_error("Trailing artifact data");
    return p;
}
}
