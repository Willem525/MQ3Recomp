#include "native_block.hpp"
#include <cstring>
#include <cstddef>
#include <type_traits>
#include <stdexcept>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#elif defined(__linux__)
#include <sys/mman.h>
#endif
namespace mq3::x64 {
NativeEntry load_trusted_code(const std::vector<std::uint8_t>& code) {
#if (defined(_M_X64) || defined(__x86_64__)) && (defined(_WIN32) || defined(__linux__))
    if(code.empty()) throw std::runtime_error("Empty code");
#if defined(_WIN32)
    void* mem = VirtualAlloc(nullptr, code.size(), MEM_COMMIT|MEM_RESERVE, PAGE_READWRITE);
    if (!mem) throw std::runtime_error("VirtualAlloc failed");
    std::shared_ptr<void> guard(mem, [](void* p){ VirtualFree(p,0,MEM_RELEASE); });
    std::memcpy(mem,code.data(),code.size());
    DWORD old{};
    if (!VirtualProtect(mem,code.size(),PAGE_EXECUTE_READ,&old) ||
        !FlushInstructionCache(GetCurrentProcess(),mem,code.size()))
        throw std::runtime_error("Executable protection/cache failed");
#else
    void* mem = mmap(nullptr,code.size(),PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    if (mem == MAP_FAILED) throw std::runtime_error("mmap failed");
    std::shared_ptr<void> guard(mem, [n=code.size()](void* p){ munmap(p,n); });
    std::memcpy(mem,code.data(),code.size());
    if (mprotect(mem,code.size(),PROT_READ|PROT_EXEC)) throw std::runtime_error("mprotect failed");
#endif
    return [guard](cpu::GuestState& state){ reinterpret_cast<void(*)(cpu::GuestState*)>(guard.get())(&state); };
#else
    (void)code;
    throw std::runtime_error("Native execution requires Windows/Linux x86-64");
#endif
}
}
