#include "guest_cpu.hpp"

#include <cstdint>
#include <iostream>
#include <vector>

namespace {
int failures = 0;
void expect(bool ok, const char* name) {
    if (!ok) { std::cerr << "FAIL: " << name << '\n'; ++failures; }
}

mq3::cpu::DecodedInstruction arm_transfer(bool load, bool byte, bool pre, bool up,
                                          bool writeback, unsigned rn, unsigned rd,
                                          unsigned offset, unsigned cond = 0xEu) {
    const auto raw = (cond << 28u) | 0x04000000u |
        (static_cast<unsigned>(pre) << 24u) |
        (static_cast<unsigned>(up) << 23u) |
        (static_cast<unsigned>(byte) << 22u) |
        (static_cast<unsigned>(writeback) << 21u) |
        (static_cast<unsigned>(load) << 20u) | (rn << 16u) |
        (rd << 12u) | (offset & 0xFFFu);
    return mq3::cpu::decode_arm(raw, 0x08001000u);
}

mq3::cpu::DecodedInstruction arm_transfer_reg(bool load, unsigned rn, unsigned rd,
                                              unsigned rm, unsigned shift_amount) {
    const auto raw = 0xE0000000u | 0x06000000u | (1u << 24u) | (1u << 23u) |
        (static_cast<unsigned>(load) << 20u) | (rn << 16u) | (rd << 12u) |
        ((shift_amount & 0x1Fu) << 7u) | (rm & 0xFu);
    return mq3::cpu::decode_arm(raw, 0x08001004u);
}
}

int main() {
    using namespace mq3::cpu;
    GuestMemory memory;
    expect(memory.write32(GuestMemory::kEwramBase, 0x78563412u) == MemoryError::None,
           "write little-endian EWRAM word");
    auto word = memory.read32(GuestMemory::kEwramBase);
    expect(word && word.value == 0x78563412u, "read little-endian EWRAM word");
    auto unaligned = memory.read32(GuestMemory::kEwramBase + 1u);
    expect(unaligned && unaligned.value == 0x12785634u,
           "unaligned ARM word load rotates aligned word right by 8");
    expect(memory.write32(GuestMemory::kEwramBase + 3u, 0xAABBCCDDu) == MemoryError::None,
           "unaligned word store accepted");
    word = memory.read32(GuestMemory::kEwramBase);
    expect(word && word.value == 0xAABBCCDDu, "word store aligns address down");
    expect(memory.write16(GuestMemory::kEwramBase + 0x10u, 0x80F1u) == MemoryError::None,
           "write little-endian halfword");
    auto half = memory.read16(GuestMemory::kEwramBase + 0x10u);
    expect(half && half.value == 0x80F1u, "read little-endian halfword");
    auto odd_half = memory.read16(GuestMemory::kEwramBase + 0x11u);
    expect(odd_half && odd_half.value == 0xF180u, "odd halfword load rotates by eight bits");
    expect(memory.write16(GuestMemory::kEwramBase + 0x13u, 0xABCDu) == MemoryError::None,
           "odd halfword store accepted");
    half = memory.read16(GuestMemory::kEwramBase + 0x12u);
    expect(half && half.value == 0xABCDu, "halfword store aligns address down");
    expect(memory.write8(GuestMemory::kIwramBase + 7u, 0x5Au) == MemoryError::None,
           "IWRAM byte write");
    auto byte = memory.read8(GuestMemory::kIwramBase + 7u);
    expect(byte && byte.value == 0x5Au, "IWRAM byte read");
    expect(!memory.read8(0x04000400u), "I/O upper boundary is unmapped");
    expect(memory.write8(GuestMemory::kEwramBase + GuestMemory::kEwramSize, 1u) == MemoryError::UnmappedAddress,
           "EWRAM upper boundary is unmapped");

    constexpr std::uint32_t palette = 0x05000000u;
    constexpr std::uint32_t vram = 0x06000000u;
    constexpr std::uint32_t oam = 0x07000000u;
    constexpr std::uint32_t dispcnt = 0x04000000u;

    expect(memory.write32(palette, 0x12345678u) == MemoryError::None &&
           memory.write8(palette + 1u, 0xABu) == MemoryError::None &&
           memory.read32(palette).value == 0x1234ABABu,
           "palette byte store replicates into the aligned halfword only");

    for (unsigned mode = 0; mode <= 5; ++mode) {
        const auto obj_start = vram + (mode < 3 ? 0x10000u : 0x14000u);
        expect(memory.write16(dispcnt, static_cast<std::uint16_t>(mode | 0x80u)) == MemoryError::None,
               "set display mode with forced blank");
        expect(memory.write16(obj_start - 2u, 0x1234u) == MemoryError::None &&
               memory.write8(obj_start - 1u, 0x56u) == MemoryError::None &&
               memory.read16(obj_start - 2u).value == 0x5656u,
               "last BG halfword accepts replicated byte");
        expect(memory.write32(obj_start, 0x12345678u) == MemoryError::None &&
               memory.write8(obj_start, 0xABu) == MemoryError::None &&
               memory.read32(obj_start).value == 0x12345678u,
               "OBJ accepts word stores and ignores byte stores");
    }

    expect(memory.write32(oam, 0x12345678u) == MemoryError::None &&
           memory.write8(oam + 1u, 0xABu) == MemoryError::None &&
           memory.read32(oam).value == 0x12345678u &&
           memory.write16(oam + 3u, 0xABCDu) == MemoryError::None &&
           memory.read32(oam).value == 0xABCD5678u,
           "OAM accepts aligned wide stores and ignores byte stores");

    memory.write16(dispcnt, 0u);
    expect(memory.write32(palette + 0x00FFFC00u, 0xCAFEBABEu) == MemoryError::None &&
           memory.read32(palette).value == 0xCAFEBABEu,
           "palette repeats through the full 16 MiB window");
    expect(memory.write16(vram + 0x00010000u, 0x1234u) == MemoryError::None &&
           memory.read16(vram + 0x00018000u).value == 0x1234u &&
           memory.read16(vram + 0x00038000u).value == 0x1234u &&
           memory.write8(vram + 0x00038000u, 0xABu) == MemoryError::None &&
           memory.read16(vram + 0x00010000u).value == 0x1234u,
           "VRAM aliases share storage and apply the physical OBJ byte rule");
    expect(memory.write8(vram + 0x00020003u, 0x99u) == MemoryError::None &&
           memory.read16(vram + 2u).value == 0x9999u,
           "VRAM period repeats BG byte stores");
    expect(memory.write16(oam + 0x400u, 0x2468u) == MemoryError::None &&
           memory.write8(oam + 0x401u, 0xFFu) == MemoryError::None &&
           memory.read16(oam).value == 0x2468u &&
           memory.contains_range(0x07FFFFFEu, 2u, true),
           "OAM aliases accept halfwords and ignore bytes");

    constexpr std::uint32_t keyinput = 0x04000130u;
    expect(memory.read16(keyinput).value == 0x03FFu, "all buttons initially released");
    memory.set_pressed_keys(0x8201u);
    expect(memory.read16(keyinput).value == 0x01FEu, "pressed buttons are active low");
    expect(memory.write8(keyinput + 1u, 0xFFu) == MemoryError::None &&
           memory.write16(keyinput, 0u) == MemoryError::None &&
           memory.write32(keyinput, 0x40010000u) == MemoryError::None &&
           memory.read32(keyinput).value == 0x400101FEu,
           "guest writes preserve KEYINPUT while allowing adjacent KEYCNT");
    memory.reset_ram(0xFFu);
    expect(memory.read32(keyinput).value == 0x000001FEu,
           "RAM reset clears KEYCNT while preserving held keys");
    memory.set_pressed_keys(0u);
    expect(memory.read16(keyinput).value == 0x03FFu, "host key release restores KEYINPUT");

    GuestState state{};
    state.r[0] = GuestMemory::kEwramBase;
    state.r[1] = 0xDEADBEEFu;
    auto str = interpret_arm_block({arm_transfer(false, false, true, true, false, 0, 1, 4)}, state, memory);
    expect(str.executed_instructions == 1u && str.rejected_instructions == 0u,
           "ARM STR immediate executes");
    auto ldr = interpret_arm_block({arm_transfer(true, false, true, true, false, 0, 2, 4)}, state, memory);
    expect(ldr.executed_instructions == 1u && state.r[2] == 0xDEADBEEFu,
           "ARM LDR immediate reads stored word");

    state.r[3] = 0x02000020u;
    state.r[4] = 0x123456ABu;
    auto strb = interpret_arm_block({arm_transfer(false, true, true, true, false, 3, 4, 0)}, state, memory);
    state.r[5] = 0u;
    auto ldrb = interpret_arm_block({arm_transfer(true, true, true, true, false, 3, 5, 0)}, state, memory);
    expect(strb.executed_instructions == 1u && ldrb.executed_instructions == 1u && state.r[5] == 0xABu,
           "STRB/LDRB transfer only low byte");

    // Register offset: LDR r10,[r0,r1,LSL #2].
    state.r[0] = GuestMemory::kEwramBase + 0x300u;
    state.r[1] = 2u;
    expect(memory.write32(state.r[0] + 8u, 0x0BADF00Du) == MemoryError::None,
           "seed register-offset load data");
    const auto reg_offset = interpret_arm_block({arm_transfer_reg(true, 0, 10, 1, 2)}, state, memory);
    expect(reg_offset.executed_instructions == 1u && state.r[10] == 0x0BADF00Du,
           "LDR register offset applies immediate LSL to Rm");

    // ARM word transfers to/from PC use ARM7TDMI pipeline/alignment rules.
    state.r[0] = GuestMemory::kEwramBase + 0x600u;
    memory.write32(state.r[0], 0x08001237u);
    const auto ldr_pc = interpret_arm_block({arm_transfer(true, false, true, true, false, 0, 15, 0)}, state, memory);
    expect(ldr_pc.executed_instructions == 1u && state.r[15] == 0x08001234u,
           "ARM LDR pc loads word-aligned target without changing state bit");
    const auto str_pc = interpret_arm_block({arm_transfer(false, false, true, true, false, 0, 15, 4)}, state, memory);
    expect(str_pc.executed_instructions == 1u &&
           memory.read32(state.r[0] + 4u).value == 0x0800100Cu,
           "ARM STR pc stores instruction address plus pipeline offset");

    // A failed condition must not touch the destination register.
    state.cpsr = 0x40000000u; // Z=1, NE fails.
    state.r[11] = 0xAAAAAAAAu;
    const auto skipped = interpret_arm_block({arm_transfer(true, false, true, true, false, 0, 11, 0, 1)}, state, memory);
    expect(skipped.skipped_instructions == 1u && state.r[11] == 0xAAAAAAAAu,
           "condition-failed LDR is skipped without changing destination");
    state.cpsr = 0u;

    state.r[6] = GuestMemory::kEwramBase + 0x100u;
    state.r[7] = 0xCAFEBABEu;
    auto pre_wb = interpret_arm_block({arm_transfer(false, false, true, true, true, 6, 7, 8)}, state, memory);
    expect(pre_wb.executed_instructions == 1u && state.r[6] == GuestMemory::kEwramBase + 0x108u,
           "pre-indexed STR performs base writeback");
    state.r[6] = GuestMemory::kEwramBase + 0x200u;
    auto post = interpret_arm_block({arm_transfer(false, false, false, false, false, 6, 7, 4)}, state, memory);
    expect(post.executed_instructions == 1u && state.r[6] == GuestMemory::kEwramBase + 0x1FCu,
           "post-indexed STR decrements and writes back");

    state.r[8] = 0x04000400u;
    state.r[9] = 0x11111111u;
    const auto rejected = interpret_arm_block({arm_transfer(false, false, true, true, true, 8, 9, 0)}, state, memory);
    expect(rejected.rejected_instructions == 1u && state.r[8] == 0x04000400u,
           "unmapped store rejects without base writeback");

    // ARM halfword and signed transfers.
    state.r[1] = GuestMemory::kEwramBase + 0x400u;
    state.r[2] = 0x0000F234u;
    const auto strh = interpret_arm_block({decode_arm(0xE1C120B2u, 0x08002000u)}, state, memory); // STRH r2,[r1,#2]
    expect(strh.executed_instructions == 1u, "ARM STRH immediate executes");
    const auto ldrh = interpret_arm_block({decode_arm(0xE1D130B2u, 0x08002004u)}, state, memory); // LDRH r3,[r1,#2]
    expect(ldrh.executed_instructions == 1u && state.r[3] == 0xF234u, "ARM LDRH zero-extends halfword");
    memory.write8(state.r[1] + 4u, 0x80u);
    const auto ldrsb = interpret_arm_block({decode_arm(0xE1D140D4u, 0x08002008u)}, state, memory); // LDRSB r4,[r1,#4]
    expect(ldrsb.executed_instructions == 1u && state.r[4] == 0xFFFFFF80u, "ARM LDRSB sign-extends byte");
    memory.write16(state.r[1] + 6u, 0x8001u);
    const auto ldrsh = interpret_arm_block({decode_arm(0xE1D150F6u, 0x0800200Cu)}, state, memory); // LDRSH r5,[r1,#6]
    expect(ldrsh.executed_instructions == 1u && state.r[5] == 0xFFFF8001u, "ARM LDRSH sign-extends halfword");
    memory.write8(state.r[1] + 9u, 0xFEu);
    state.r[1] += 8u;
    const auto ldrsh_odd = interpret_arm_block({decode_arm(0xE1D160F1u, 0x08002010u)}, state, memory); // LDRSH r6,[r1,#1]
    expect(ldrsh_odd.executed_instructions == 1u && state.r[6] == 0xFFFFFFFEu,
           "odd-address ARM LDRSH sign-extends addressed byte");

    // Thumb STRH register-offset and LDRH immediate forms.
    state.r[0] = 2u;
    state.r[1] = GuestMemory::kEwramBase + 0x500u;
    state.r[2] = 0x1234ABCDu;
    state.r[1] = GuestMemory::kEwramBase + 0x500u;
    state.r[2] = 0xABCDu;
    const auto t_strh2 = interpret_arm_block({decode_thumb(0x520Au, 0x08003002u)}, state, memory); // STRH r2,[r1,r0]
    expect(t_strh2.executed_instructions == 1u, "Thumb STRH register-offset executes");
    const auto t_ldrh = interpret_arm_block({decode_thumb(0x884Bu, 0x08003004u)}, state, memory); // LDRH r3,[r1,#2]
    expect(t_ldrh.executed_instructions == 1u && state.r[3] == 0xABCDu, "Thumb LDRH immediate zero-extends");
    state.r[2] = 0x1357u;
    const auto t_strh_imm = interpret_arm_block({decode_thumb(0x804Au, 0x08003005u)}, state, memory); // STRH r2,[r1,#2]
    expect(t_strh_imm.executed_instructions == 1u, "Thumb STRH immediate executes");
    const auto t_ldrh_reg = interpret_arm_block({decode_thumb(0x5A0Bu, 0x08003006u)}, state, memory); // LDRH r3,[r1,r0]
    expect(t_ldrh_reg.executed_instructions == 1u && state.r[3] == 0x1357u, "Thumb LDRH register-offset zero-extends");
    state.r[0] = 3u;
    memory.write8(state.r[1] + 3u, 0xFEu);
    const auto t_ldrsb = interpret_arm_block({decode_thumb(0x560Bu, 0x08003006u)}, state, memory); // LDSB r3,[r1,r0]
    expect(t_ldrsb.executed_instructions == 1u && state.r[3] == 0xFFFFFFFEu,
           "Thumb LDSB sign-extends byte");
    state.r[0] = 4u;
    memory.write16(state.r[1] + 4u, 0x8001u);
    const auto t_ldrsh = interpret_arm_block({decode_thumb(0x5E0Bu, 0x08003008u)}, state, memory); // LDSH r3,[r1,r0]
    expect(t_ldrsh.executed_instructions == 1u && state.r[3] == 0xFFFF8001u,
           "Thumb LDSH sign-extends halfword");

    const auto no_memory = interpret_arm_block({arm_transfer(true, false, true, true, false, 0, 10, 0)}, state);
    expect(no_memory.rejected_instructions == 1u, "legacy interpreter overload rejects memory op explicitly");

    expect(memory.write8(11u, 0xFFu) == MemoryError::None &&
           memory.write16(0x3FFFu, 0xFFFFu) == MemoryError::None &&
           memory.write32(0x3FFCu, 1u) == MemoryError::None &&
           memory.contains_range(0x3FFCu, 4u, true) &&
           !memory.contains_range(0x3FFCu, 5u, true) &&
           memory.write8(0x4000u, 0u) == MemoryError::UnmappedAddress &&
           !memory.read8(11u), "BIOS write window and boundary");
    GuestMemory lcd;
    constexpr auto status = 0x04000004u;
    constexpr auto vcount = status + 2u;
    lcd.write32(status, 0xFFFFA0FFu);
    expect(lcd.read16(vcount).value == 0 && lcd.read8(status).value == 0x38,
           "VCOUNT and status bits ignore guest stores");
    lcd.advance_lcd(1005);
    expect((lcd.read8(status).value & 2u) == 0, "before HBlank");
    lcd.advance_lcd(1);
    expect((lcd.read8(status).value & 2u) != 0, "HBlank starts");
    lcd.advance_lcd(160u * 1232u - 1006u);
    expect(lcd.read16(vcount).value == 160 && lcd.read8(status).value == 0x3D,
           "line compare and VBlank start");
    lcd.advance_lcd(67u * 1232u);
    expect(lcd.read16(vcount).value == 227 && lcd.read8(status).value == 0x38,
           "VBlank flag clears on final line");
    lcd.advance_lcd(1232u);
    expect(lcd.read16(vcount).value == 0, "frame wraps to line zero");

    GuestMemory dma;
    dma.write32(0x02000000u, 0x12345678u);
    dma.write32(0x02000004u, 0x9ABCDEF0u);
    dma.write32(0x040000D4u, 0x02000000u);
    dma.write32(0x040000D8u, 0x06000000u);
    expect(dma.write32(0x040000DCu, 0xC4000002u) == MemoryError::None &&
           dma.read32(0x06000000u).value == 0x12345678u &&
           dma.read32(0x06000004u).value == 0x9ABCDEF0u &&
           dma.read16(0x040000DEu).value == 0x4400u &&
           dma.read16(0x04000202u).value == 0x0800u,
           "immediate word DMA3 copies data, clears enable and requests IRQ");
    dma.write32(0x040000D8u, 0x03007FFEu);
    expect(dma.write32(0x040000DCu, 0x81000002u) == MemoryError::UnmappedAddress &&
           dma.read16(0x03007FFEu).value == 0u,
           "DMA3 rejects an unmapped destination before copying any data");

    constexpr auto command = 0x02000100u;
    constexpr auto response = 0x02000200u;
    constexpr auto eeprom = 0x0D000000u;
    for (unsigned i = 0; i < 73u; ++i)
        dma.write16(command + 2u * i, (i == 0u || (i >= 8u && i < 72u && i % 2u == 0u)) ? 1u : 0u);
    dma.write32(0x040000D4u, command);
    dma.write32(0x040000D8u, eeprom);
    expect(dma.write32(0x040000DCu, 0x80000049u) == MemoryError::None,
           "EEPROM accepts a six-bit-address write request");
    for (unsigned i = 0; i < 9u; ++i) dma.write16(command + 2u * i, i < 2u ? 1u : 0u);
    expect(dma.write32(0x040000DCu, 0x80000009u) == MemoryError::None,
           "EEPROM accepts a six-bit-address read request");
    dma.write32(0x040000D4u, eeprom);
    dma.write32(0x040000D8u, response);
    expect(dma.write32(0x040000DCu, 0x80000044u) == MemoryError::None &&
           dma.read16(eeprom).value == 1u, "EEPROM returns data and becomes ready");
    for (unsigned i = 0; i < 68u; ++i)
        expect(dma.read16(response + 2u * i).value == unsigned(i >= 4u && i % 2u == 0u),
               "EEPROM response preserves serial bit order");

    GuestMemory serial;
    serial.write16(0x04000120u, 0x1234u);
    serial.write16(0x04000128u, 0x60FFu);
    expect(serial.read32(0x04000120u).value == 0xFFFFFFFFu &&
           serial.read16(0x04000128u).value == 0x60C3u,
           "disconnected multiplayer SIO status and receive data");
    serial.write16(0x04000134u, 0x8000u);
    expect(serial.read16(0x04000120u).value == 0x1234u,
           "GPIO mode disables multiplayer register view");

    GuestMemory video;
    video.write16(0x04000000u, 0x0300u);
    video.write16(0x04000008u, 0x1000u);
    video.write16(0x0400000Au, 0x1180u);
    video.write16(0x05000000u, 0x7C00u);
    video.write16(0x05000002u, 0x001Fu);
    video.write16(0x05000004u, 0x03E0u);
    video.write16(0x06008000u, 1u);
    video.write16(0x06008800u, 2u);
    video.write16(0x06000020u, 0x0001u);
    video.write16(0x06000080u, 0x0202u);
    auto frame = video.render_mode0();
    expect(frame[0] == 0x001Fu && frame[1] == 0x03E0u && frame[2] == 0x7C00u,
           "mode 0 renders 4bpp and 8bpp layers with transparent pixels and priority ties");
    for (unsigned object = 0; object < 128; ++object)
        video.write16(0x07000000u + object * 8u, 0x0200u);
    video.write16(0x04000000u, 0x1300u);
    video.write16(0x05000202u, 0x7FE0u);
    video.write16(0x06010020u, 0x0001u);
    video.write16(0x07000000u, 0u);
    video.write16(0x07000004u, 0x0401u);
    video.write16(0x07000008u, 0u);
    video.write16(0x0700000Cu, 1u);
    frame = video.render_mode0();
    expect(frame[0] == 0x001Fu, "earlier OBJ obscures later OBJ even behind BG");
    video.write16(0x04000008u, 0x1001u);
    video.write16(0x0400000Au, 0x1181u);
    video.write16(0x05000204u, 0x7C1Fu);
    video.write16(0x06010040u, 2u);
    video.write16(0x0700000Cu, 2u);
    expect(video.render_mode0().front() == 0x7C1Fu,
           "a later higher-priority OBJ covers an earlier foreground OBJ");
    video.write16(0x0700000Cu, 0x0402u);
    expect(video.render_mode0().front() == 0x7FE0u, "equal OBJ priorities retain OAM order");
    video.write16(0x0700000Cu, 1u);
    video.write16(0x04000008u, 0x1000u);
    video.write16(0x0400000Au, 0x1180u);
    video.write16(0x07000002u, 0x1000u);
    frame = video.render_mode0();
    expect(frame[0] == 0x7FE0u && frame[7] == 0x7FE0u,
           "OBJ flips, palette and tie priority over BG");
    video.write16(0x07000002u, 0u);
    video.write16(0x04000000u, 0x1100u);
    video.write16(0x04000050u, 0x1041u);
    video.write16(0x04000052u, 0x0808u);
    expect(video.render_mode0().front() == 0x3DEFu, "alpha BG blends with the OBJ behind it");
    video.write16(0x04000000u, 0x1300u);
    video.write16(0x04000050u, 0u);
    video.write16(0x07000000u, 0x0400u);
    video.write16(0x07000004u, 1u);
    video.write16(0x07000002u, 0u);
    video.write16(0x04000050u, 0x0100u);
    video.write16(0x04000052u, 0x0808u);
    expect(video.render_mode0().front() == 0x3DEFu, "semitransparent OBJ blends over BG0");
    video.write16(0x04000050u, 0x0241u);
    video.write16(0x04000000u, 0x0300u);
    expect(video.render_mode0().front() == 0x01EFu, "alpha BG blends against next visible layer");
    video.write16(0x04000050u, 0u);
    video.write16(0x04000000u, 0x1300u);
    video.write16(0x07000000u, 0x0300u); // Affine, double-size canvas.
    video.write16(0x07000002u, 16u);
    video.write16(0x07000004u, 1u);
    video.write16(0x07000006u, 0x0100u);
    video.write16(0x0700000Eu, 0u);
    video.write16(0x07000016u, 0u);
    video.write16(0x0700001Eu, 0x0100u);
    frame = video.render_mode0();
    expect(frame[4u * 240u + 20u] == 0x7FE0u && frame[16] == 0x7C00u,
           "affine identity centers the tile inside the double-size box");

    video.write16(0x04000000u, 0x0080u);
    expect(video.render_mode0().back() == 0x7FFFu, "forced blank renders white");
    GuestMemory bitmap;
    bitmap.write16(0x04000000u, 0x0403u);
    bitmap.write16(0x06000000u, 0x001Fu);
    expect(bitmap.render_frame().front() == 0x001Fu, "mode 3 direct color");
    bitmap.write16(0x04000000u, 0x0414u);
    bitmap.write16(0x05000002u, 0x03E0u);
    bitmap.write16(0x0600A000u, 0x0001u);
    expect(bitmap.render_frame().front() == 0x03E0u, "mode 4 palette and second page");
    bitmap.write16(0x04000050u, 0x00C4u);
    bitmap.write16(0x04000054u, 8u);
    expect(bitmap.render_frame().front() == 0x0200u, "brightness applies to selected BG2");


    GuestMemory affine_bg;
    affine_bg.write16(0x04000000u, 0x0402u);
    affine_bg.write16(0x0400000Cu, 0x1000u);
    affine_bg.write16(0x04000020u, 0x0100u);
    affine_bg.write16(0x04000026u, 0x0100u);
    affine_bg.write16(0x06008000u, 1u);
    affine_bg.write16(0x06000040u, 1u);
    affine_bg.write16(0x05000002u, 0x7C00u);
    expect(affine_bg.render_frame().front() == 0x7C00u, "affine BG uses its 8bpp tilemap");

    GuestMemory scroll;
    scroll.write16(0x04000000u, 0x0100u);
    scroll.write16(0x04000008u, 0x1000u);
    scroll.write16(0x05000002u, 0x001Fu);
    scroll.write16(0x05000004u, 0x03E0u);
    scroll.write16(0x06008000u, 1u);
    for (unsigned row = 0; row < 8u; ++row)
        scroll.write16(0x06000020u + row * 4u, 0x0021u);
    scroll.write32(0x02000000u, 1u);
    scroll.write32(0x040000B0u, 0x02000000u);
    scroll.write32(0x040000B4u, 0x04000010u);
    scroll.write32(0x040000B8u, 0xA6600001u);
    scroll.advance_lcd(160u * 1232u);
    const auto shifted = scroll.render_frame();
    expect(shifted[0] == 0x001Fu && shifted[240u] == 0x03E0u, "HBlank DMA changes scroll on next scanline");
    scroll.write16(0x04000000u, 0x4100u);
    scroll.write16(0x04000042u, 0x00F0u);
    scroll.write16(0x04000046u, 0x01A0u);
    scroll.write16(0x04000048u, 0x0100u);
    const auto windowed = scroll.render_frame();
    expect(windowed[0] == 0u && windowed[240u] == 0x03E0u, "WIN1 masks backgrounds above the water line");
    scroll.write16(0x04000000u, 0u);
    scroll.write16(0x04000010u, 0u);
    scroll.write16(0x04000000u, 0x0100u);
    expect(scroll.render_frame()[240u] == 0x001Fu, "reactivated layer ignores the previous frame's scroll");
    scroll.write16(0x040000BAu, 0u);
    scroll.write16(0x040000BAu, 0xA660u);
    scroll.advance_lcd(228u * 1232u);
    expect(scroll.render_frame()[240u] == 0x03E0u, "reactivated layer uses the next completed scroll table");


    GuestMemory stationary_profile;
    stationary_profile.write16(0x04000000u, 0x0200u);
    stationary_profile.write16(0x0400000Au, 0x1000u);
    stationary_profile.write16(0x05000002u, 0x001Fu);
    stationary_profile.write16(0x05000004u, 0x03E0u);
    stationary_profile.write16(0x06008000u, 1u);
    for (unsigned row = 0; row < 8u; ++row)
        stationary_profile.write16(0x06000020u + row * 4u, 0x0021u);
    stationary_profile.write32(0x040000B0u, 0x02000000u);
    stationary_profile.write32(0x040000B4u, 0x04000014u);
    stationary_profile.write32(0x040000B8u, 0xA6600001u);
    stationary_profile.advance_lcd(160u * 1232u);
    expect(stationary_profile.render_frame().front() == 0x001Fu, "completed flat BG1 profile");
    stationary_profile.write16(0x040000BAu, 0u);
    stationary_profile.write16(0x04000014u, 1u);
    for (unsigned line = 0; line < 160u; ++line)
        stationary_profile.write32(0x02000000u + line * 4u, 1u);
    stationary_profile.write16(0x040000BAu, 0xA660u);
    stationary_profile.advance_lcd((68u + 146u) * 1232u);
    expect(stationary_profile.render_frame().front() == 0x03E0u,
           "current flat BG1 position replaces the previous frame's uniform scroll");

    GuestMemory boss_scroll;
    boss_scroll.write16(0x05000002u, 0x001Fu);
    boss_scroll.write16(0x05000004u, 0x03E0u);
    boss_scroll.write16(0x060104C0u, 1u); // Old offset samples tile 1, row 4.
    boss_scroll.write16(0x0600F140u, 2u); // New offset samples tile 2, row 2.
    boss_scroll.write16(0x06000030u, 1u);
    boss_scroll.write16(0x06000048u, 2u);
    boss_scroll.write16(0x04000000u, 0x0800u);
    boss_scroll.write16(0x0400000Eu, 0x9E02u);
    boss_scroll.write16(0x0400001Eu, 0x019Cu);
    boss_scroll.write32(0x040000B0u, 0x02000000u);
    boss_scroll.write32(0x040000B4u, 0x04000010u);
    boss_scroll.write32(0x040000B8u, 0xA2600001u);
    boss_scroll.advance_lcd(160u * 1232u);
    boss_scroll.write16(0x0400000Eu, 0x5E02u);
    boss_scroll.write16(0x04000000u, 0u);
    boss_scroll.advance_lcd(3u * 228u * 1232u);
    boss_scroll.write16(0x04000000u, 0x0800u);
    expect(boss_scroll.render_frame().front() == 0u, "replacement BG3 map waits while the old offset is still live");
    boss_scroll.advance_lcd(228u * 1232u);
    boss_scroll.write16(0x0400001Eu, 0x002Au);
    expect(boss_scroll.render_frame().front() == 0x03E0u,
           "replacement BG3 map uses the new live offset while the old table is latched");
    boss_scroll.advance_lcd(228u * 1232u);
    expect(boss_scroll.render_frame().front() == 0x03E0u,
           "replacement BG3 map resumes per-line scroll with the new table");

    GuestMemory multi_scroll;
    multi_scroll.write16(0x04000000u, 0x0200u);
    multi_scroll.write16(0x0400000Au, 0x1000u);
    multi_scroll.write16(0x05000002u, 0x001Fu);
    multi_scroll.write16(0x05000004u, 0x03E0u);
    multi_scroll.write16(0x06008000u, 1u);
    for (unsigned row = 0; row < 8u; ++row)
        multi_scroll.write16(0x06000020u + row * 4u, 0x0021u);
    multi_scroll.write32(0x030031A0u, 0x00030009u);
    multi_scroll.write32(0x030031A4u, 1u);
    multi_scroll.write32(0x040000B0u, 0x030031A0u);
    multi_scroll.write32(0x040000B4u, 0x04000010u);
    multi_scroll.write32(0x040000B8u, 0xA6600002u);
    multi_scroll.advance_lcd(1232u);
    expect(multi_scroll.read32(0x04000010u).value == 0x00030009u &&
           multi_scroll.read32(0x04000014u).value == 1u, "HBlank DMA writes both BG0 and BG1 scroll pairs");
    multi_scroll.advance_lcd(159u * 1232u);
    const auto shifted_bg1 = multi_scroll.render_frame();
    expect(shifted_bg1[0] == 0x001Fu && shifted_bg1[240u] == 0x03E0u &&
           shifted_bg1[480u] == 0x001Fu, "HBlank DMA advances by two words each scanline");

    // Phase 5 transfers six halfwords to BG1–BG3 in each visible HBlank.
    for (unsigned i = 0; i < 12u; ++i)
        multi_scroll.write16(0x030031A0u + i * 2u, static_cast<std::uint16_t>(i + 1u));
    multi_scroll.write16(0x040000BAu, 0u);
    multi_scroll.write32(0x040000B4u, 0x04000014u);
    multi_scroll.write32(0x040000B8u, 0xA2600006u);
    multi_scroll.advance_lcd(1232u * 69u);
    expect(multi_scroll.read16(0x04000014u).value == 1u &&
           multi_scroll.read16(0x0400001Eu).value == 6u, "phase 5 DMA writes six halfwords");
    multi_scroll.advance_lcd(1232u);
    expect(multi_scroll.read16(0x04000014u).value == 7u &&
           multi_scroll.read16(0x0400001Eu).value == 12u, "phase 5 DMA reloads destination and advances source");

    GuestMemory sound;
    sound.write32(0x02000000u, 0x40404040u);
    sound.write32(0x040000BCu, 0x02000000u);
    sound.write32(0x040000C0u, 0x040000A0u);
    sound.write16(0x040000C6u, 0xB640u);
    sound.write16(0x04000082u, 0x0304u);
    sound.write16(0x04000084u, 0x0080u);
    sound.write32(0x04000100u, 0x0080FE00u);
    sound.advance_lcd(1024u);
    const auto pcm = sound.audio_samples();
    expect(pcm.size() == 4u && pcm[2] == 8192 && pcm[3] == 8192, "DMA FIFO produces stereo Direct Sound");
    sound.clear_audio_samples();
    expect(sound.audio_samples().empty(), "audio buffer drains");

    GuestMemory pulse;
    pulse.write16(0x04000084u, 0x0080u);
    pulse.write16(0x04000080u, 0x1277u); // Pulse 1 left, pulse 2 right.
    pulse.write16(0x04000082u, 2u);
    pulse.write16(0x04000062u, 0xF03Fu);
    pulse.write16(0x04000064u, 0xC000u);
    pulse.write16(0x04000068u, 0x8100u);
    pulse.write16(0x0400006Cu, 0x8000u);
    pulse.advance_lcd(512u);
    expect(pulse.audio_samples()[0] == 1920 && pulse.audio_samples()[1] == 1024,
           "both square channels contribute to the selected stereo sides");
    pulse.advance_lcd(65536u);
    auto square_samples = pulse.audio_samples();
    expect(square_samples[square_samples.size()-2u] == 0 && square_samples.back() == -1024,
           "square-wave duration expires independently of the other channel");
    pulse.clear_audio_samples();
    pulse.advance_lcd(262144u - 65536u);
    square_samples = pulse.audio_samples();
    expect(square_samples.back() == 896, "square-wave envelope decreases at the configured rate");
    pulse.clear_audio_samples();
    pulse.write16(0x04000084u, 0u);
    pulse.write16(0x04000084u, 0x0080u);
    pulse.advance_lcd(512u);
    expect(pulse.audio_samples()[0] == 0 && pulse.audio_samples()[1] == 0,
           "master audio disable clears square playback");

    GuestMemory effects;
    effects.write16(0x04000084u, 0x0080u);
    effects.write16(0x04000080u, 0x4877u); // Wave left, noise right.
    effects.write16(0x04000082u, 2u);
    effects.write16(0x04000070u, 0x0040u);
    effects.write16(0x04000090u, 0xFFFFu);
    effects.write16(0x04000070u, 0x0080u);
    expect(effects.read16(0x04000090u).value == 0u, "wave RAM CPU reads the opposite bank");
    effects.write16(0x04000072u, 0x2000u);
    effects.write16(0x04000074u, 0x8000u);
    effects.write16(0x04000078u, 0xF000u);
    effects.write16(0x0400007Cu, 0x8000u);
    effects.advance_lcd(512u);
    expect(effects.audio_samples()[0] == 1920 && effects.audio_samples()[1] == 1920,
           "programmed wave and LFSR noise contribute independently to stereo");
    effects.write16(0x04000070u, 0u);
    effects.advance_lcd(512u);
    expect(effects.audio_samples()[2] == 0 && effects.audio_samples()[3] != 0,
           "disabling the wave leaves noise playing");

    GuestMemory frame_phase;
    frame_phase.write16(0x04000000u, 0x1040u); // Mode 0, OBJ, 1D tile mapping.
    frame_phase.write16(0x05000202u, 0x001Fu);
    frame_phase.write16(0x05000204u, 0x7C00u);
    for (unsigned object = 0; object < 128u; ++object)
        frame_phase.write16(0x07000000u + object * 8u, 0x0200u);
    frame_phase.write16(0x07000000u, 0u);
    for (unsigned offset = 0; offset < 32u; offset += 4u)
        frame_phase.write32(0x06010000u + offset, 0x11111111u);
    expect(frame_phase.lcd_frame_index() == 0u && frame_phase.render_frame()[0] == 0x001Fu,
           "first visible frame uses the initial synthetic OBJ tile");
    frame_phase.advance_lcd(197500u);
    frame_phase.write16(0x07000004u, 1u); // OAM changes in VBlank before tile upload.
    expect(frame_phase.lcd_frame_index() == 0u && frame_phase.render_frame()[0] == 0u,
           "a mid-VBlank snapshot can temporarily combine new OAM with old OBJ VRAM");
    frame_phase.advance_lcd(32500u);
    for (unsigned offset = 0; offset < 32u; offset += 4u)
        frame_phase.write32(0x06010020u + offset, 0x22222222u);
    expect(frame_phase.lcd_frame_index() == 0u, "late VBlank OBJ upload is not a frame boundary");
    frame_phase.advance_lcd(280896u - 230000u);
    expect(frame_phase.lcd_frame_index() == 1u && frame_phase.render_frame()[0] == 0x7C00u,
           "LCD frame boundary presents OAM and OBJ VRAM after both VBlank writes");

    GuestMemory bios_bus;
    std::vector<std::uint8_t> bios(0x4000u);
    bios[0xE4u] = 1u;
    bios[0x13Cu] = 2u;
    bios[0x144u] = 3u;
    bios[0x190u] = 4u;
    bios_bus.attach_bios(std::move(bios));
    expect(bios_bus.read32(0x34u).value == 1u, "external BIOS startup latch");
    bios_bus.update_bios_irq_latch(false);
    expect(bios_bus.read32(0x34u).value == 2u, "external BIOS IRQ entry latch");
    bios_bus.update_bios_irq_latch(true);
    expect(bios_bus.read32(0x34u).value == 3u, "external BIOS IRQ return latch");
    bios_bus.complete_bios_swi();
    expect(bios_bus.read32(0x34u).value == 4u, "external BIOS SWI return latch");

    if (failures) return 1;
    std::cout << "All guest memory tests passed\n";
    return 0;
}
