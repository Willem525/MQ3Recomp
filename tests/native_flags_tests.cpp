#include "native_program.hpp"
#include <array>
#include <iostream>
#include <random>
int main() {
    using namespace mq3;
    unsigned count=0;
    auto check = [&](std::uint32_t word, std::uint32_t a, std::uint32_t b, std::uint32_t cpsr) {
        auto d=cpu::decode_arm(word,0x08000000);
        ir::BasicBlock block; block.instructions.push_back(ir::lower(d));
        cpu::GuestState actual; actual.r[0]=a; actual.r[1]=b; actual.cpsr=cpsr;
        auto expected=actual;
        auto result=cpu::interpret_arm_block({d},expected);
        if(result.rejected_instructions || result.executed_instructions!=1) return false;
        x64::execute_native_block(block,actual); ++count;
        if(actual.r!=expected.r || actual.cpsr!=expected.cpsr) {
            std::cerr << std::hex << word << ' ' << a << ' ' << b << " CPSR " << actual.cpsr << " expected " << expected.cpsr << '\n'; return false;
        }
        return true;
    };
    constexpr std::array<std::uint32_t,7> values{0,1,2,0x7fffffff,0x80000000,0xfffffffe,0xffffffff};
    constexpr std::array<std::uint32_t,6> words{0xE0902001,0xE0502001,0xE0901001,0xE0501001,0xE2902001,0xE2502001};
    for(auto w:words) for(auto a:values) for(auto b:values) for(unsigned f=0;f<16;++f)
        if(!check(w,a,b,(f<<28)|0x01234567)) return 1;
    std::mt19937 rng(42);
    for(unsigned i=0;i<1000;++i) if(!check(words[i%words.size()],rng(),rng(),rng())) return 2;
    // A subsequent flag-neutral operation must preserve the last guest flags.
    ir::BasicBlock block; std::vector<cpu::DecodedInstruction> decoded;
    for(auto w:{0xE2900001u,0xE2501001u,0xE2812002u}) { decoded.push_back(cpu::decode_arm(w,0x08000000+4*static_cast<unsigned>(decoded.size()))); block.instructions.push_back(ir::lower(decoded.back())); }
    cpu::GuestState a; a.r[0]=0xffffffff; a.cpsr=0x1234567; auto b=a;
    auto result=cpu::interpret_arm_block(decoded,b); x64::execute_native_block(block,a);
    if(result.rejected_instructions || a.r!=b.r || a.cpsr!=b.cpsr) return 3;
    constexpr std::array thumb_encodings{0x1842u, 0x1A42u, 0x1C42u, 0x1E42u, 0x1C10u};
    constexpr std::array arm_encodings{0xE0902001u, 0xE0502001u, 0xE2902001u,
                                       0xE2502001u, 0xE2920000u};
    for (std::size_t index = 0; index < thumb_encodings.size(); ++index) {
        const auto raw = thumb_encodings[index];
        const auto instruction = cpu::decode_thumb(static_cast<std::uint16_t>(raw), 0x08000000u);
        ir::BasicBlock thumb;
        thumb.isa = cpu::Isa::Thumb;
        thumb.instructions.push_back(ir::lower(instruction));
        for (auto left : values) {
            for (auto right : values) {
                cpu::GuestState actual{};
                actual.r[0] = left;
                actual.r[1] = right;
                actual.r[2] = right;
                actual.cpsr = 0xF000003Fu;
                auto expected = actual;
                const auto reference = cpu::decode_arm(arm_encodings[index], 0x08000000u);
                const auto interpreted = cpu::interpret_arm_block({reference}, expected);
                x64::execute_native_block(thumb, actual);
                if (interpreted.executed_instructions != 1u ||
                    actual.r != expected.r || actual.cpsr != expected.cpsr) {
                    std::cerr << "Thumb ADD/SUB mismatch for 0x" << std::hex << raw << '\n';
                    return 4;
                }
            }
        }
    }
    for (unsigned op = 0; op < 3; ++op) {
        for (unsigned immediate = 0; immediate < 32; ++immediate) {
            // Shift r1 into r2 while preserving the original r1.
            const auto raw = static_cast<std::uint16_t>((op << 11u) | (immediate << 6u) | 0xAu);
            ir::BasicBlock thumb;
            thumb.isa = cpu::Isa::Thumb;
            thumb.instructions.push_back(ir::lower(cpu::decode_thumb(raw, 0x08000000u)));
            for (auto source : values) {
                cpu::GuestState actual{};
                actual.r[1] = source;
                actual.cpsr = 0xF000003Fu;
                auto carry = 1u;
                auto expected = source;
                if (op == 0 && immediate != 0) {
                    expected = source << immediate;
                    carry = (source >> (32u - immediate)) & 1u;
                } else if (op != 0) {
                    const auto amount = immediate != 0 ? immediate : 32u;
                    carry = (source >> (amount - 1u)) & 1u;
                    expected = op == 1
                        ? (amount == 32u ? 0u : source >> amount)
                        : static_cast<std::uint32_t>(
                            static_cast<std::int32_t>(source) >> (amount == 32u ? 31u : amount));
                }
                const auto flags = (expected & 0x80000000u) |
                                   (expected == 0u ? 0x40000000u : 0u) |
                                   (carry << 29u) | 0x1000003Fu;
                x64::execute_native_block(thumb, actual);
                if (actual.r[1] != source || actual.r[2] != expected || actual.cpsr != flags) {
                    std::cerr << "Thumb shift mismatch for 0x" << std::hex << raw << '\n';
                    return 5;
                }
            }
        }
    }
    for (unsigned op : {0u, 1u, 8u, 12u, 13u, 14u, 15u}) {
        const auto raw = static_cast<std::uint16_t>(0x4008u | (op << 6u));
        ir::BasicBlock thumb;
        thumb.isa = cpu::Isa::Thumb;
        thumb.instructions.push_back(ir::lower(cpu::decode_thumb(raw, 0x08000000u)));
        for (auto left : values) {
            for (auto right : values) {
                cpu::GuestState actual{};
                actual.r[0] = left;
                actual.r[1] = right;
                actual.cpsr = 0xF000003Fu;
                const auto result = op == 1u ? left ^ right :
                                    op == 12u ? left | right :
                                    op == 13u ? left * right : op == 14u ? left & ~right :
                                    op == 15u ? ~right : left & right;
                const auto flags = (result & 0x80000000u) |
                                   (result == 0u ? 0x40000000u : 0u) | 0x3000003Fu;
                x64::execute_native_block(thumb, actual);
                if (actual.r[0] != (op == 8u ? left : result) ||
                    actual.r[1] != right || actual.cpsr != flags) return 6;
            }
        }
    }
    constexpr std::array thumb_alu{0x4248u, 0x4288u, 0x42C8u};
    constexpr std::array arm_alu{0xE0520001u, 0xE1500001u, 0xE1700001u};
    for (std::size_t i = 0; i < thumb_alu.size(); ++i) {
        ir::BasicBlock thumb;
        thumb.isa = cpu::Isa::Thumb;
        thumb.instructions.push_back(ir::lower(cpu::decode_thumb(
            static_cast<std::uint16_t>(thumb_alu[i]), 0x08000000u)));
        for (auto left : values) {
            for (auto right : values) {
                cpu::GuestState actual{};
                actual.r[0] = left;
                actual.r[1] = right;
                actual.r[2] = 0u;
                actual.cpsr = 0xF000003Fu;
                auto expected = actual;
                const auto reference = cpu::decode_arm(arm_alu[i], 0x08000000u);
                const auto interpreted = cpu::interpret_arm_block({reference}, expected);
                x64::execute_native_block(thumb, actual);
                if (interpreted.executed_instructions != 1u ||
                    actual.r != expected.r || actual.cpsr != expected.cpsr) return 7;
            }
        }
    }
    // SUB SP,#508; MOV r2,SP; ADD r3,SP,#12; ADD SP,#508;
    // ADR r4,#16 (from halfword-aligned PC); MOV r8,r3; MOV r5,r8.
    constexpr std::array stack_ops{0xB0FFu, 0x466Au, 0xAB03u, 0xB07Fu,
                                   0xA404u, 0x4698u, 0x4645u};
    ir::BasicBlock stack_block;
    stack_block.isa = cpu::Isa::Thumb;
    std::uint32_t stack_pc = 0x08000002u;
    for (auto raw : stack_ops) {
        stack_block.instructions.push_back(ir::lower(cpu::decode_thumb(
            static_cast<std::uint16_t>(raw), stack_pc)));
        stack_pc += 2u;
    }
    cpu::GuestState stack_state{};
    stack_state.r[13] = 0x03007F00u;
    stack_state.cpsr = 0xA000003Fu;
    x64::execute_native_block(stack_block, stack_state);
    if (stack_state.r[13] != 0x03007F00u || stack_state.r[2] != 0x03007D04u ||
        stack_state.r[3] != 0x03007D10u || stack_state.r[4] != 0x0800001Cu ||
        stack_state.r[8] != stack_state.r[3] || stack_state.r[5] != stack_state.r[3] ||
        stack_state.cpsr != 0xA000003Fu) return 8;
    ir::BasicBlock branch;
    branch.start = 0x08000000u;
    branch.end = branch.start + 2u;
    branch.isa = cpu::Isa::Thumb;
    branch.instructions.push_back(ir::lower(cpu::decode_thumb(0x46F7u, branch.start)));
    stack_state.r[14] = 0x08000103u;
    stack_state.r[15] = branch.start;
    const auto branch_result = x64::PreparedProgram({branch}).run(stack_state, 0x08000102u, 1);
    if (branch_result.reason != x64::StopReason::Exit || stack_state.r[15] != 0x08000102u ||
        stack_state.cpsr != 0xA000003Fu) return 9;
    ir::BasicBlock multiply;
    multiply.start = 0x08000000u;
    multiply.end = multiply.start + 4u;
    multiply.instructions.push_back(ir::lower(cpu::decode_arm(0xE0832190u, multiply.start)));
    cpu::GuestMemory memory;
    cpu::GuestState product{};
    product.r[0] = 0xFFFFFFFFu;
    product.r[1] = 2u;
    product.r[15] = multiply.start;
    product.cpsr = 0xF000001Fu;
    const auto product_run = x64::PreparedProgram({multiply}, true).run(
        product, multiply.end, 1u, &memory);
    if (product_run.reason != x64::StopReason::Exit || product.r[2] != 0xFFFFFFFEu ||
        product.r[3] != 1u || product.cpsr != 0xF000001Fu) return 10;
    std::cout << count << " differential NZCV cases passed plus multi-instruction block\n";
}
