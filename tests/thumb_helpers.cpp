#include "native_memory.hpp"
#include <stdexcept>
#include <iostream>
using namespace mq3;
int main(){try{cpu::GuestState s{};cpu::GuestMemory m;s.cpsr=0x3f;s.r[13]=0x03000100;s.r[0]=42;s.r[14]=0x08000101;
 auto run=[&](unsigned raw,unsigned pc=0x08000000){x64::compile_thumb_helper(cpu::decode_thumb(raw,pc))(s,m);};
 run(0xb501);if(s.r[13]!=0x030000f8||m.read32(s.r[13]).value!=42||m.read32(s.r[13]+4).value!=0x08000101)throw std::runtime_error("push");
 s.r[0]=0;run(0xbd01);if(s.r[0]!=42||s.r[15]!=0x08000100||s.r[13]!=0x03000100||!(s.cpsr&32))throw std::runtime_error("pop");
 m.attach_rom({0,0,0,0,0x78,0x56,0x34,0x12});run(0x4800);if(s.r[0]!=0x12345678)throw std::runtime_error("literal");
 x64::compile_thumb_helper(cpu::decode_thumb(0xf000,0x08000000,0xf802))(s,m);if(s.r[15]!=0x08000008||s.r[14]!=0x08000005)throw std::runtime_error("BL");
 s.r[13]=0x03000000;bool rejected=false;try{run(0xb501);}catch(const std::runtime_error&){rejected=true;}if(!rejected||s.r[13]!=0x03000000)throw std::runtime_error("range");
 constexpr unsigned address = 0x02000100u;
 s.r[1] = address;
 s.r[0] = 0x12345678u;
 run(0x6008); // STR r0, [r1]
 run(0x784Au); // LDRB r2, [r1, #1]
 run(0x804Au); // STRH r2, [r1, #2]
 run(0x884Bu); // LDRH r3, [r1, #2]
 if (m.read32(address).value != 0x00565678u || s.r[3] != 0x56u)
     throw std::runtime_error("Thumb immediate memory widths");
 s.r[1] = 0x04000400u;
 rejected = false;
 try { run(0x884Bu); } catch (const std::runtime_error&) { rejected = true; }
 if (!rejected || s.r[3] != 0x56u) throw std::runtime_error("unmapped Thumb halfword");
 s.r[0] = address;
 s.r[1] = address + 0x20u;
 s.r[2] = 2u;
 run(0xDF0B); // Two halfwords.
 if (m.read32(s.r[1]).value != 0x00565678u)
     throw std::runtime_error("CpuSet halfword copy");
 s.r[2] = 0x05000004u;
 run(0xDF0B); // Four words, fixed source.
 if (m.read32(s.r[1] + 12u).value != 0x00565678u)
     throw std::runtime_error("CpuSet word fill");
 s.r[1] = address + 0x40u;
 s.r[2] = 0x01000001u;
 run(0xDF0C); // One requested word rounds up to eight.
 if (m.read32(s.r[1] + 28u).value != 0x00565678u || m.read32(s.r[1] + 32u).value != 0u)
     throw std::runtime_error("CpuFastSet word fill");
 s.r[1] = 0x0203FFFCu;
 s.r[2] = 0x05000002u;
 rejected = false;
 try { run(0xDF0B); } catch (const std::runtime_error&) { rejected = true; }
 if (!rejected || m.read32(s.r[1]).value != 0u) throw std::runtime_error("BIOS copy preflight");
 // Post-boss transition issues a halfword copy into the unused low bus range.
 s.r[0] = 0x02025CB0u;
 s.r[1] = 0x0000C000u;
 s.r[2] = 0x100u;
 m.write16(s.r[0], 0x1234u);
 run(0xDF0B);
 if (m.read16(s.r[0]).value != 0x1234u || m.read16(s.r[1]))
     throw std::runtime_error("CpuSet discards unmapped low-address writes");
 // Real CpuSet uses word-aligned block transfers and aligned halfword writes.
 s.r[0] = address + 1u;
 s.r[1] = address + 0x61u;
 s.r[2] = 0x04000001u;
 run(0xDF0B);
 if (m.read32(address + 0x60u).value != 0x00565678u)
     throw std::runtime_error("CpuSet aligns word transfers");
 s.r[1] = address + 0x65u;
 s.r[2] = 1u;
 run(0xDF0B);
 if (m.read16(address + 0x64u).value != m.read16(address + 1u).value)
     throw std::runtime_error("CpuSet preserves odd halfword source bus behavior");
 s.r[0] = 0x01000000u;
 s.r[2] = 1u;
 run(0xDF0B);
 if (m.read16(address + 0x64u).value != m.read16(address + 1u).value)
     throw std::runtime_error("CpuSet ignores source outside BIOS transfer regions");
 s.r[13] = address;
 s.r[1] = 0x3ABCAB12u;
 run(0x9103); // STR r1, [sp, #12]
 run(0x9A03); // LDR r2, [sp, #12]
 if (s.r[2] != 0x3ABCAB12u || s.r[13] != address ||
     m.read32(address + 12u).value != s.r[1]) throw std::runtime_error("SP-relative transfer");
 s.r[0] = address + 0x80u;
 s.r[1] = 0x12345678u;
 s.r[3] = 0x87654321u;
 run(0xC00A); // STMIA r0!, {r1,r3}
 if (s.r[0] != address + 0x88u || m.read32(address + 0x84u).value != s.r[3])
     throw std::runtime_error("Thumb STMIA writeback");
 s.r[0] -= 8u;
 run(0xC814); // LDMIA r0!, {r2,r4}
 if (s.r[0] != address + 0x88u || s.r[2] != s.r[1] || s.r[4] != s.r[3])
     throw std::runtime_error("Thumb LDMIA order");
 if (m.read32(0x34u).value != 0xE3A02004u ||
     m.read32(0x35u).value != 0x04E3A020u ||
     m.read16(0x36u).value != 0xE3A0u ||
     !m.contains_range(0x3FFCu, 4u) || m.contains_range(0x3FFCu, 5u))
     throw std::runtime_error("BIOS protected readback");
 s.r[1] = address;
 s.r[2] = 0u;
 m.write8(address, 0xA5u);
 run(0x5688); // LDRSB r0, [r1,r2]
 if (s.r[0] != 0xFFFFFFA5u) throw std::runtime_error("Thumb signed register-offset load");
 cpu::GuestMemory lcd;
 lcd.write8(0x04000004u, 8u);
 if (lcd.wait_for_vblank()) throw std::runtime_error("VBlank with IE disabled");
 lcd.write16(0x04000200u, 1u);
 lcd.advance_lcd(160u * 1232u - 1u);
 if (lcd.read16(0x04000202u).value != 0u) throw std::runtime_error("Early VBlank request");
 lcd.advance_lcd(1u);
 if (lcd.read16(0x04000202u).value != 1u) throw std::runtime_error("Missing VBlank request");
 lcd.write16(0x04000202u, 0u);
 if (lcd.read16(0x04000202u).value != 1u) throw std::runtime_error("IF cleared by zero");
 lcd.write16(0x04000202u, 1u);
 if (lcd.read16(0x04000202u).value != 0u) throw std::runtime_error("IF acknowledge");
 lcd.advance_lcd(1232u);
 x64::compile_thumb_helper(cpu::decode_thumb(0xDF05u, 0x08000000u))(s, lcd);
 if (lcd.read16(0x04000006u).value != 160u || lcd.read16(0x04000202u).value != 1u)
     throw std::runtime_error("VBlankIntrWait must leave the next event pending for IRQ dispatch");
 cpu::GuestMemory compressed;
 compressed.attach_rom({0x10, 7, 0, 0, 0x20, 'A', 'B', 0x20, 1});
 s.r[0] = 0x08000000u;
 s.r[1] = address;
 x64::compile_thumb_helper(cpu::decode_thumb(0xDF11u, s.r[0]))(s, compressed);
 if (compressed.read32(address).value != 0x42414241u ||
     compressed.read16(address + 4u).value != 0x4241u ||
     compressed.read8(address + 6u).value != 'A') throw std::runtime_error("LZ77 overlap");
 s.r[1] = 0x06000000u;
 x64::compile_thumb_helper(cpu::decode_thumb(0xDF12u, s.r[0]))(s, compressed);
 if (compressed.read32(s.r[1] + 4u).value != 0x00414241u)
     throw std::runtime_error("LZ77 halfword output");
 compressed.attach_rom({0x10, 7, 0, 0, 0x40, 'C', 0, 1});
 s.r[1] = address;
 rejected = false;
 try { x64::compile_thumb_helper(cpu::decode_thumb(0xDF11u, s.r[0]))(s, compressed); }
 catch (const std::runtime_error&) { rejected = true; }
 if (!rejected || compressed.read8(address).value != 'A')
     throw std::runtime_error("LZ77 invalid back-reference must leave destination intact");
 compressed.attach_rom({0x30, 1, 0, 0, 0x10, 'D'});
 x64::compile_thumb_helper(cpu::decode_thumb(0xDF11u, s.r[0]))(s, compressed);
 if (compressed.read8(address).value != 'D' || compressed.read8(address + 1u).value != 'B')
     throw std::runtime_error("LZ77 BIOS ignores the low header byte");
 s.r[0] = 0x105D1C78u;
 s.r[1] = 0x02025CB0u;
 compressed.write32(s.r[1], 0x12345678u);
 x64::compile_thumb_helper(cpu::decode_thumb(0xDF11u, 0x08118D98u))(s, compressed);
 if (compressed.read32(s.r[1]).value != 0x12345678u)
     throw std::runtime_error("LZ77 BIOS rejects the wizard transition source without writing");
 cpu::GuestMemory open_bus;
 open_bus.attach_rom({0x08, 0x78, 0x48, 0x88, 0x0C, 0xD0, 0x09, 0xD1});
 s.r[15] = 0x08000000u;
 s.r[1] = 0xFFFFFFF0u;
 x64::compile_thumb_helper(cpu::decode_thumb(0x7808u, s.r[15]))(s, open_bus);
 if (s.r[0] != 0x0Cu) throw std::runtime_error("Thumb open bus byte");
 s.r[15] += 2u;
 x64::compile_thumb_helper(cpu::decode_thumb(0x8848u, s.r[15]))(s, open_bus);
 if (s.r[0] != 0xD109u) throw std::runtime_error("Thumb open bus halfword");
 s.r[15] = 0x08000000u;
 s.r[1] = 0x0000FFF1u;
 x64::compile_thumb_helper(cpu::decode_thumb(0x7808u, s.r[15]))(s, open_bus);
 if (s.r[0] != 0xD0u) throw std::runtime_error("Thumb open bus byte lane");
 const auto lsr = x64::compile_thumb_helper(cpu::decode_thumb(0x40CDu, 0x08000000u));
 s.r[5] = 0x80000001u;
 s.r[1] = 32u;
 s.cpsr = 0x1000003Fu;
 lsr(s, m);
 if (s.r[5] != 0u || s.cpsr != 0x7000003Fu)
     throw std::runtime_error("Thumb LSR by 32 must set C and Z, preserving V");
 s.r[5] = 0x80000001u;
 s.r[1] = 256u;
 lsr(s, m);
 if (s.r[5] != 0x80000001u || s.cpsr != 0xB000003Fu)
     throw std::runtime_error("Thumb register shift uses low byte and preserves C for zero");
 std::cout<<"Thumb helper tests passed\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
