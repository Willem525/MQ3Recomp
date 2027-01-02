#include "native_program.hpp"
#include "eeprom_file.hpp"
#include "rom_identity.hpp"
#include "psr.hpp"
#include "x64_translator.hpp"
#ifdef MQ3_SDL_WINDOW
#include "boot_window.hpp"
#include "gamepad_capture.hpp"
#ifdef MQ3_RUNTIME_MODULE
#define SDL_MAIN_HANDLED 1
#endif
#include <SDL3/SDL_main.h>
#endif
#include <algorithm>
#include <array>
#include <charconv>
#include <optional>
#include <iostream>
#include <fstream>
#include <sstream>
#include <filesystem>
#include <cstdio>
#include <unordered_map>
#include <stdexcept>
#include <string_view>
#include <vector>
using namespace mq3;
namespace {

std::filesystem::path argument_path(const char* path) {
#if defined(_WIN32) && defined(MQ3_SDL_WINDOW)
    // The launcher worker supplies UTF-8 arguments on Windows.
    const std::string_view utf8(path);
    return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
#else
    return std::filesystem::path(path);
#endif
}

template <typename Frame>
std::uint32_t frame_fingerprint(const Frame& frame) {
    std::uint32_t fingerprint = 2166136261u;
    for (const auto pixel : frame) {
        fingerprint = (fingerprint ^ (pixel & 255u)) * 16777619u;
        fingerprint = (fingerprint ^ (pixel >> 8u)) * 16777619u;
    }
    return fingerprint;
}

template <typename Frame>
void save_snapshot(const char* path, const Frame& frame) {
    auto* output = std::fopen(path, "wbx");
    if (!output) throw std::runtime_error("Could not create new frame snapshot");
    bool success = std::fputs("P6\n240 160\n255\n", output) >= 0;
    for (const auto pixel : frame) {
        for (unsigned shift : {0u, 5u, 10u}) {
            const auto channel = (pixel >> shift) & 31u;
            if (std::fputc(static_cast<int>((channel << 3u) | (channel >> 2u)), output) == EOF)
                success = false;
        }
    }
    if (std::fclose(output) != 0 || !success)
        throw std::runtime_error("Could not write frame snapshot");
}

enum class InputProbe { None, Start, Movement, Confirm, StageIdle, StageRight, StageJump, StageScript, StageWindow };
struct WatchTable { std::uint32_t base{}, stride{}, count{}, field{}; };
constexpr unsigned kInputComparisonBudget = 32000000u;
constexpr unsigned kStageCheckpoint = 96000000u;
constexpr unsigned kStageInputBudget = 98000000u;
constexpr unsigned kLongStageInputBudget = 220000000u;

bool trace_cartridge(cpu::GuestState& state, cpu::GuestMemory& memory,
                     std::optional<std::uint32_t> watch, std::optional<WatchTable> table,
                     std::optional<std::uint32_t> watch_pc, InputProbe probe,
                     unsigned budget, const char* snapshot,
                     const std::vector<std::pair<unsigned, unsigned>>* stage_inputs
#ifdef MQ3_SDL_WINDOW
                     , bool show_window, EepromFile* save
#endif
                     ) {
    // The guest clock is still an approximation until CPU and bus wait cycles are modeled.
    // Two cycles per operation avoids exhausting a whole GBA frame before the game
    // completes its logic update in sprite-heavy scenes.
    constexpr unsigned approximate_cycles_per_operation = 2u;
    constexpr unsigned operations_per_frame = 280896u / approximate_cycles_per_operation;
    std::unordered_map<std::uint64_t, x64::PreparedProgram> programs;
    struct CachedProgram {
        std::uint64_t key{};
        const x64::PreparedProgram::Entry* entry{};
    };
    // The backing map keeps node addresses stable across rehashes.
    std::vector<CachedProgram> hot_programs(4096);
    constexpr auto irq_return = 0x00000138u;
    constexpr std::array<unsigned, 6> saved_registers{0, 1, 2, 3, 12, 14};
    unsigned irq_entries = 0;
    std::uint32_t path_fingerprint = 2166136261u;
    std::optional<std::uint16_t> last_value;
    std::vector<std::optional<std::uint16_t>> last_table_values(table ? table->count : 0u);
#ifdef MQ3_SDL_WINDOW
    // A GBA frame is 280896 cycles at 16.777216 MHz.
    constexpr Uint64 frame_period_ns = 16742706u;
    Uint64 next_frame_ns = 0;
    Uint64 next_save_ns = 0;
    unsigned observed_writes = 0;
    std::optional<BootWindow> window;
    if (show_window && probe != InputProbe::StageWindow) window.emplace(true);
    std::uint64_t presented_lcd_frame = memory.lcd_frame_index();
#endif
    for (std::uint64_t step = 0; ; ++step) {
        if (table && step % operations_per_frame == 0u) {
            for (std::uint32_t index = 0; index < table->count; ++index) {
                const auto address = table->base + index * table->stride + table->field;
                const auto value = memory.read16(address);
                if (!value) throw std::runtime_error("Unmapped table watch address");
                if (last_table_values[index] != value.value) {
                    std::cout << "Table 0x" << std::hex << address << " = 0x" << value.value
                              << " frame " << std::dec << step / operations_per_frame << '\n';
                    last_table_values[index] = value.value;
                }
            }
        }
#ifdef MQ3_SDL_WINDOW
        if (show_window && !window && step >= kStageCheckpoint &&
            step % operations_per_frame == 0u) {
            window.emplace(true);
            presented_lcd_frame = memory.lcd_frame_index();
        }
        if (window) {
            // Present after the LCD frame wraps. Sampling in VBlank can combine
            // newly copied OAM with OBJ tiles that the game has not uploaded yet.
            const auto lcd_frame = memory.lcd_frame_index();
            if (lcd_frame != presented_lcd_frame) {
                presented_lcd_frame = lcd_frame;
                const auto now = SDL_GetTicksNS();
                const auto guest_time = window->guest_time_before_wait(now);
                if (next_frame_ns > now) SDL_DelayPrecise(next_frame_ns - now);
                const auto pacing_time = SDL_GetTicksNS() - now;
                // Rebase after a stall of a full frame to avoid catch-up bursts.
                if (next_frame_ns == 0u || now - std::min(now, next_frame_ns) >= frame_period_ns)
                    next_frame_ns = now;
                next_frame_ns += frame_period_ns;
                if (save && now >= next_save_ns) {
                    const bool updated = save->flush(memory);
                    const auto writes = memory.eeprom_write_count();
                    if (writes != observed_writes) {
                        std::cout << "EEPROM: " << std::dec << writes - observed_writes
                                  << " write requests; file " << (updated ? "updated" : "unchanged") << std::endl;
                        observed_writes = writes;
                    }
                    next_save_ns = now + 1000000000u;
                }
                if (!window->update(memory, guest_time, pacing_time)) return window->restart_requested();
            }
        } else if (show_window) {
            if (step % operations_per_frame == 0u) memory.clear_audio_samples();
        } else
#endif
        if (budget == kInputComparisonBudget && step % operations_per_frame == 0u) {
            const auto display = memory.read16(0x04000000u).value;
            std::cout << "Frame sample " << std::dec << step / operations_per_frame
                      << " step=" << step << " irq=" << irq_entries
                      << " keys=0x" << std::hex << memory.read16(0x04000130u).value
                      << " lcd=0x" << display;
            if ((display & 7u) == 0u)
                std::cout << " pixels=0x" << frame_fingerprint(memory.render_mode0());
            std::array<std::uint16_t, 512> oam{};
            for (unsigned i = 0; i < oam.size(); ++i)
                oam[i] = memory.read16(0x07000000u + i * 2u).value;
            std::cout << " oam=0x" << frame_fingerprint(oam);
            std::cout << " path=0x" << path_fingerprint << '\n';
        }
#ifdef MQ3_SDL_WINDOW
        if (!show_window && step == budget) break;
#else
        if (step == budget) break;
#endif
        if (probe != InputProbe::None && step % operations_per_frame == 0u) {
            const auto frame = step / operations_per_frame;
            const bool stage_probe = probe == InputProbe::StageIdle || probe == InputProbe::StageRight ||
                probe == InputProbe::StageJump || probe == InputProbe::StageScript ||
                probe == InputProbe::StageWindow;
            if (stage_probe && step >= kStageCheckpoint) {
                if (probe != InputProbe::StageWindow) {
                    unsigned keys = probe == InputProbe::StageRight ? 0x10u :
                        probe == InputProbe::StageJump && frame % 8u < 4u ? 1u : 0u;
                    if (probe == InputProbe::StageScript && stage_inputs) {
                        const auto first_stage_frame =
                            (kStageCheckpoint + operations_per_frame - 1u) / operations_per_frame;
                        const auto stage_frame = static_cast<unsigned>(frame - first_stage_frame);
                        const auto next = std::upper_bound(
                            stage_inputs->begin(), stage_inputs->end(), stage_frame,
                            [](unsigned value, const auto& event) { return value < event.first; });
                        keys = next == stage_inputs->begin() ? 0u : (next - 1)->second;
                    }
                    memory.set_pressed_keys(static_cast<std::uint16_t>(keys));
                }
            } else {
                const bool pressed = frame >= 44u && (frame % 4u) < 2u;
                const bool movement = (probe == InputProbe::Movement || probe == InputProbe::Confirm || stage_probe) && frame >= 285u;
                // Match the Start control run exactly until the movement interval.
                const unsigned direction = (frame % 48u) < 24u ? 0x10u : 0x20u;
                const bool confirm = movement && (probe == InputProbe::Confirm || stage_probe) && frame % 4u == 0u;
                memory.set_pressed_keys(static_cast<std::uint16_t>(
                    (pressed ? 8u : 0u) | (movement ? direction : 0u) | (confirm ? 1u : 0u)));
            }
        }
        if (state.r[15] == irq_return && (state.cpsr & 31u) == 0x12u) {
            auto sp = state.r[13];
            for (auto reg : saved_registers) {
                state.r[reg] = memory.read32(sp).value;
                sp += 4u;
            }
            state.r[13] = sp;
            const auto return_pc = state.r[14] - 4u;
            const auto saved_cpsr = state.bank_spsr[2];
            cpu::switch_mode(state, saved_cpsr & 31u);
            state.cpsr = saved_cpsr;
            state.r[15] = return_pc;
            memory.update_bios_irq_latch(true);
        }
        if (!(state.cpsr & 0x80u) && memory.irq_pending()) {
            const auto handler = memory.read32(0x03007FFCu).value;
            const auto sp = state.bank_sp_lr[2][0] - 24u;
            if (!handler || !memory.contains_range(sp, 24u, true))
                throw std::runtime_error("Invalid BIOS IRQ handler or stack");
            const auto saved_cpsr = state.cpsr;
            const auto return_link = state.r[15] + 4u;
            cpu::switch_mode(state, 0x12u);
            state.bank_spsr[2] = saved_cpsr;
            state.cpsr = (state.cpsr & ~32u) | 0x80u;
            state.r[13] = sp;
            state.r[14] = return_link;
            for (unsigned index = 0; index < saved_registers.size(); ++index)
                memory.write32(sp + index * 4u, state.r[saved_registers[index]]);
            state.r[0] = 0x04000000u;
            state.r[14] = irq_return;
            state.r[15] = handler & ~3u;
            memory.update_bios_irq_latch(false);
            ++irq_entries;
        }
        const auto pc = state.r[15];
        if (watch_pc && pc == *watch_pc) {
            std::cout << "Call PC=0x" << std::hex << pc << " r0=0x" << state.r[0]
                      << " r1=0x" << state.r[1] << " r2=0x" << state.r[2]
                      << " r4=0x" << state.r[4] << " lr=0x" << state.r[14]
                      << " step " << std::dec << step << '\n';
        }
        path_fingerprint = (path_fingerprint ^ pc ^ (state.cpsr & 32u)) * 16777619u;
        if (watch) {
            const auto value = memory.read16(*watch);
            if (!value) throw std::runtime_error("Unmapped trace watch address");
            if (last_value != value.value) {
                std::cout << "Watch 0x" << std::hex << *watch << " = 0x" << value.value
                          << " at PC=0x" << pc << ", step " << std::dec << step << '\n';
                last_value = value.value;
            }
        }
        const bool cartridge = pc >= 0x08000000u && pc < 0x0E000000u;
        const bool ram = (pc >> 24u) == 2u || (pc >> 24u) == 3u;
        if (!cartridge && !ram)
            throw std::runtime_error("Trace left executable cartridge/RAM regions at PC=0x" +
                                     [&] { std::ostringstream value; value << std::hex << pc; return value.str(); }());

        const bool thumb = (state.cpsr & 32u) != 0u;
        auto key = (std::uint64_t(pc) << 1u) | unsigned(thumb);
        try {
            // RAM code can be replaced by the guest. Include the fetched bytes
            // in its cache key, including the second halfword of a Thumb BL.
            if (ram) {
                const auto first = memory.read16(pc);
                const auto second = memory.read16(pc + 2u);
                if (!first || (!thumb && !second))
                    throw std::runtime_error("Trace could not fetch RAM instruction");
                key |= std::uint64_t(first.value) << 32u;
                key |= std::uint64_t(second.value) << 48u;
                if (second) key |= std::uint64_t{1} << 31u;
            }
            auto& cached = hot_programs[((key >> 2u) ^ (key >> 32u) ^ (key >> 48u) ^ (key & 1u)) &
                                        (hot_programs.size() - 1u)];
            if (cached.key != key || !cached.entry) {
                auto entry = programs.find(key);
                if (entry == programs.end()) {
                    cpu::DecodedInstruction decoded;
                    if (thumb) {
                        const auto first = memory.read16(pc);
                        const auto second = memory.read16(pc + 2u);
                        if (!first) throw std::runtime_error("Trace could not read Thumb instruction");
                        decoded = second ? cpu::decode_thumb(first.value, pc, second.value)
                                         : cpu::decode_thumb(first.value, pc);
                    } else {
                        const auto word = memory.read32(pc);
                        if (!word) throw std::runtime_error("Trace could not read ARM instruction");
                        decoded = cpu::decode_arm(word.value, pc);
                    }
                    ir::BasicBlock block;
                    block.start = pc;
                    block.end = pc + decoded.size;
                    block.isa = decoded.isa;
                    block.instructions = {ir::lower(decoded)};
                    if (ram && !thumb && decoded.kind == cpu::InstructionKind::DataProcessing &&
                            decoded.rd != 15u && decoded.mnemonic != "msr" && decoded.mnemonic != "mrs" &&
                            x64::translate_block(block).rejected_instructions) {
                        entry = programs.try_emplace(key, x64::PreparedProgram::arm_reference(decoded)).first;
                    } else {
                        entry = programs.try_emplace(key, std::vector<ir::BasicBlock>{block}, true).first;
                    }
                }
                const auto* executable = entry->second.single_memory_entry(pc, thumb);
                if (!executable) throw std::runtime_error("No instruction prepared");
                cached = {key, executable};
            }
#ifdef MQ3_SDL_WINDOW
            if (window) memory.set_video_instruction(pc, state.r[14]);
#endif
            cached.entry->execute(state, &memory);
            memory.advance_lcd(approximate_cycles_per_operation);
        } catch (const std::runtime_error& error) {
            std::cerr << "Trace stopped after " << std::dec << step << " operations at PC=0x"
                      << std::hex << pc << (thumb ? " Thumb: " : " ARM: ")
                      << error.what() << " after " << std::dec << irq_entries << " IRQ entries" << '\n';
            throw;
        }
    }
    if ((memory.read16(0x04000000u).value & 7u) == 0u) {
        const auto frame = memory.render_mode0();
        if (snapshot) save_snapshot(snapshot, frame);
        const auto backdrop = memory.read16(0x05000000u).value & 0x7FFFu;
        const auto colored = std::count_if(frame.begin(), frame.end(),
            [backdrop](auto pixel) { return pixel != backdrop; });
        std::cout << "Mode 0 fingerprint: 0x" << std::hex << frame_fingerprint(frame) << '\n';
        std::cout << "Mode 0 snapshot: " << std::dec << colored << " pixels differ from backdrop\n";
    }
    else if (snapshot) {
        throw std::runtime_error("Frame snapshot requires video mode 0");
    }
    std::cout << "Execution path fingerprint: 0x" << std::hex << path_fingerprint << '\n';
    std::cout << "Trace budget reached: " << std::dec << budget
              << " operations, PC=0x" << std::hex << state.r[15] << ", IRQ entries=" << std::dec << irq_entries << '\n';
    return false;
}

} // namespace

#ifdef MQ3_RUNTIME_MODULE
static int run_runtime(int argc, char** argv) {
#else
int main(int argc, char** argv) {
#endif
try {
#ifdef MQ3_SDL_WINDOW
 if (argc == 2 && std::string_view(argv[1]) == "--capture-gamepad") return capture_gamepad_button();
 if (argc == 2 && std::string_view(argv[1]) == "--version") {
     std::cout << MQ3_BUILD_VERSION << std::endl;
     return 0;
 }
#endif
 const char* budget_operations_arg = nullptr;
 if (argc >= 4 && std::string_view(argv[argc - 2]) == "--budget-operations") {
     budget_operations_arg = argv[argc - 1];
     argc -= 2;
 }
 const char* save_path = nullptr;
 if (argc >= 4 && std::string_view(argv[argc - 2]) == "--save") {
     save_path = argv[argc - 1];
     argc -= 2;
 }
 const char* eeprom_readonly_path = nullptr;
 if (argc >= 4 && std::string_view(argv[argc - 2]) == "--eeprom-readonly") {
     eeprom_readonly_path = argv[argc - 1];
     argc -= 2;
 }
  const char* snapshot = nullptr;
 if (argc >= 4 && std::string_view(argv[argc - 2]) == "--snapshot") {
     snapshot = argv[argc - 1];
     argc -= 2;
 }
 const char* bios_path = nullptr;
 if (argc >= 4 && std::string_view(argv[argc - 2]) == "--bios") {
     bios_path = argv[argc - 1];
     argc -= 2;
 }
#ifdef MQ3_SDL_WINDOW
 const bool stage_window = argc == 3 && std::string_view(argv[2]) == "--window-stage";
 const bool show_window = stage_window || (argc == 3 && std::string_view(argv[2]) == "--window");
 if (show_window) std::cout << "Runtime: " << MQ3_BUILD_VERSION << std::endl;
#else
 constexpr bool show_window = false;
 constexpr bool stage_window = false;
#endif
 const bool table_args = argc == 8 && std::string_view(argv[3]) == "--watch-table";
 const bool pc_args = argc == 5 && std::string_view(argv[3]) == "--watch-pc";
 const bool script_watch_address = argc == 7 && std::string_view(argv[3]) == "--stage-inputs" &&
     std::string_view(argv[5]) == "--watch-address";
 const bool script_watch_pc = argc == 7 && std::string_view(argv[3]) == "--stage-inputs" &&
     std::string_view(argv[5]) == "--watch-pc";
 const bool script_args = (argc == 5 && std::string_view(argv[3]) == "--stage-inputs") ||
     script_watch_address || script_watch_pc;
 const bool has_probe = argc == 3 || argc == 4 || table_args || pc_args || script_args;
 const bool start_probe = has_probe && std::string_view(argv[2]) == "--trace-start";
 const bool long_probe = has_probe && std::string_view(argv[2]) == "--trace-long";
 const bool movement = has_probe && std::string_view(argv[2]) == "--trace-movement";
 const bool movement_control = has_probe && std::string_view(argv[2]) == "--trace-movement-control";
 const bool extended = has_probe && std::string_view(argv[2]) == "--trace-extended";
 const bool confirm = extended || (has_probe && std::string_view(argv[2]) == "--trace-confirm");
 const bool stage_idle = has_probe && std::string_view(argv[2]) == "--trace-stage-idle";
 const bool stage_right_long = has_probe && std::string_view(argv[2]) == "--trace-stage-right-long";
 const bool stage_right = stage_right_long || (has_probe && std::string_view(argv[2]) == "--trace-stage-right");
 const bool stage_jump_long = has_probe && std::string_view(argv[2]) == "--trace-stage-jump-long";
 const bool stage_jump = stage_jump_long || (has_probe && std::string_view(argv[2]) == "--trace-stage-jump");
 const bool stage_script = script_args && std::string_view(argv[2]) == "--trace-stage-script-long";
 const auto probe = stage_window ? InputProbe::StageWindow : stage_script ? InputProbe::StageScript : stage_jump ? InputProbe::StageJump : stage_right ? InputProbe::StageRight : stage_idle ? InputProbe::StageIdle : confirm ? InputProbe::Confirm : movement ? InputProbe::Movement :
     (start_probe || movement_control) ? InputProbe::Start : InputProbe::None;
 unsigned budget = stage_right_long || stage_jump_long || stage_script ? kLongStageInputBudget : stage_idle || stage_right || stage_jump ? kStageInputBudget : extended ? kStageCheckpoint : movement || movement_control || confirm ? kInputComparisonBudget :
     start_probe || long_probe ? 20000000u : 2000000u;
 if (budget_operations_arg) {
     if (!stage_script) throw std::runtime_error("Extended budget requires a stage input script");
     std::string_view input(budget_operations_arg);
     unsigned requested{};
     const auto parsed = std::from_chars(input.data(), input.data() + input.size(), requested);
     if (parsed.ec != std::errc{} || parsed.ptr != input.data() + input.size() ||
         requested < kStageInputBudget || requested > 1000000000u)
         throw std::runtime_error("Expected 98000000 to 1000000000 trace operations");
     budget = requested;
 }
 const bool trace = (argc >= 3 && std::string_view(argv[2]) == "--trace") || start_probe || long_probe || movement || movement_control || confirm || stage_idle || stage_right || stage_jump || stage_script;
 std::optional<std::uint32_t> watch;
 if (trace && (argc == 4 || script_watch_address)) {
     std::string_view address(argv[script_watch_address ? 6 : 3]);
     if (address.starts_with("0x")) address.remove_prefix(2);
     std::uint32_t value{};
     const auto parsed = std::from_chars(address.data(), address.data() + address.size(), value, 16);
     if (parsed.ec != std::errc{} || parsed.ptr != address.data() + address.size() || (value & 1u))
         throw std::runtime_error("Expected an even hexadecimal watch address");
     watch = value;
 }
 std::optional<WatchTable> table;
 std::optional<std::uint32_t> watch_pc;
 if (trace && (pc_args || script_watch_pc)) {
     std::string_view address(argv[script_watch_pc ? 6 : 4]);
     if (address.starts_with("0x")) address.remove_prefix(2);
     std::uint32_t value{};
     const auto parsed = std::from_chars(address.data(), address.data() + address.size(), value, 16);
     if (parsed.ec != std::errc{} || parsed.ptr != address.data() + address.size() || (value & 1u))
         throw std::runtime_error("Expected an even hexadecimal PC watch address");
     watch_pc = value;
 }
 if (trace && table_args) {
     auto hex_value = [](const char* argument) {
         std::string_view input(argument);
         if (input.starts_with("0x")) input.remove_prefix(2);
         std::uint32_t value{};
         const auto parsed = std::from_chars(input.data(), input.data() + input.size(), value, 16);
         if (parsed.ec != std::errc{} || parsed.ptr != input.data() + input.size())
             throw std::runtime_error("Expected hexadecimal table watch values");
         return value;
     };
     table = WatchTable{hex_value(argv[4]), hex_value(argv[5]),
                        hex_value(argv[6]), hex_value(argv[7])};
     if (!table->stride || !table->count || table->count > 128u ||
         table->field >= table->stride || (table->stride & 1u))
         throw std::runtime_error("Invalid table watch range");
     const auto end = std::uint64_t(table->base) +
                      std::uint64_t(table->count - 1u) * table->stride + table->field;
     if (((std::uint64_t(table->base) + table->field) & 1u) || end > 0xFFFFFFFEu)
         throw std::runtime_error("Invalid table watch range");
 }
 std::vector<std::pair<unsigned, unsigned>> stage_inputs;
 if (stage_script) {
     std::ifstream input(argument_path(argv[4]));
     if (!input) throw std::runtime_error("Could not open stage input script");
     std::string line;
     while (std::getline(input, line)) {
         std::istringstream stream(line);
         std::string frame_text, keys_text, extra;
         if (!(stream >> frame_text) || frame_text.starts_with('#')) continue;
         if (!(stream >> keys_text) || (stream >> extra))
             throw std::runtime_error("Expected FRAME HEX_KEYS per stage input line");
         unsigned frame{}, keys{};
         auto parsed = std::from_chars(frame_text.data(), frame_text.data() + frame_text.size(), frame);
         if (parsed.ec != std::errc{} || parsed.ptr != frame_text.data() + frame_text.size())
             throw std::runtime_error("Invalid stage input frame");
         std::string_view hex(keys_text);
         if (hex.starts_with("0x")) hex.remove_prefix(2);
         parsed = std::from_chars(hex.data(), hex.data() + hex.size(), keys, 16);
         if (parsed.ec != std::errc{} || parsed.ptr != hex.data() + hex.size() ||
             keys > 0x3ffu || (!stage_inputs.empty() && frame <= stage_inputs.back().first) ||
             stage_inputs.size() >= 4096u)
             throw std::runtime_error("Invalid stage input order or keys");
         stage_inputs.emplace_back(frame, keys);
     }
     if (!input.eof()) throw std::runtime_error("Could not read stage input script");
 }
 if ((save_path && !show_window) || (eeprom_readonly_path && (!trace || show_window || save_path)) ||
     (snapshot && !trace) ||
     (argc > 4 && !table_args && !pc_args && !script_args) ||
     (argc > 2 && !trace && !show_window)) {
     std::cerr << "Usage: mq3_boot_prefix [rom.gba [--trace [hex-watch-address] | --trace-start | --trace-long | --trace-movement | --trace-movement-control | --trace-confirm | --trace-extended | --trace-stage-idle | --trace-stage-right | --trace-stage-right-long | --trace-stage-jump | --trace-stage-jump-long | --trace-stage-script-long --stage-inputs FILE [--watch-address HEX_ADDR | --watch-pc HEX_PC]] [--watch-table HEX_BASE HEX_STRIDE HEX_COUNT HEX_FIELD | --watch-pc HEX_PC] [--bios gba_bios.bin] [--snapshot frame.ppm] [--eeprom-readonly LOCAL_COPY.sav] [--budget-operations N]]\n";
#ifdef MQ3_SDL_WINDOW
     std::cerr << "Window: mq3_boot_window rom.gba --window[-stage] [--bios gba_bios.bin] [--save game.sav]\n";
#endif
     return 2;
 }
 const bool real_rom = argc >= 2;
 cpu::GuestMemory m; cpu::GuestState s{}; s.cpsr=0x1f;
 if (eeprom_readonly_path) {
     const auto path = argument_path(eeprom_readonly_path);
     if (!std::filesystem::is_regular_file(path))
         throw std::runtime_error("Expected a regular read-only EEPROM file");
     const auto size = std::filesystem::file_size(path);
     if (size != 512u && size != 8192u)
         throw std::runtime_error("Expected a 512- or 8192-byte read-only EEPROM file");
     std::vector<std::uint8_t> raw(static_cast<std::size_t>(size));
     std::ifstream input(path, std::ios::binary);
     if (!input.read(reinterpret_cast<char*>(raw.data()),
                     static_cast<std::streamsize>(raw.size())) ||
         input.peek() != std::char_traits<char>::eof() || input.bad())
         throw std::runtime_error("Could not read the complete EEPROM file");
     auto image = m.eeprom_image();
     image.fill(0xFFu);
     std::copy(raw.begin(), raw.end(), image.begin());
     m.load_eeprom_image(image);
     std::cout << "Trace EEPROM SHA-256: " << mq3::sha256(raw) << '\n';
 }
 if (bios_path) {
     std::ifstream input(argument_path(bios_path), std::ios::binary);
     std::vector<std::uint8_t> bios(0x4000u);
     if (!input.read(reinterpret_cast<char*>(bios.data()), bios.size()) ||
         input.peek() != std::char_traits<char>::eof() ||
         mq3::sha256(bios) != "fd2547724b505f487e6dcb29ec2ecff3af35a841a77ab2e85fd87350abd36570")
         throw std::runtime_error("Expected the verified 16 KiB GBA BIOS image");
     m.attach_bios(std::move(bios));
     std::cout << "External GBA BIOS verified\n";
 }
 constexpr unsigned base=0x08000000;
 std::vector<unsigned char> bytes(256); unsigned words[]={0xea00002e,0xe3a00012,0xe129f000,0xe59fd028,0xe3a0001f,0xe129f000,0xe59fd018,0xe59f101c,0xe28f0020,0xe5810000,0xe59f1014,0xe1a0e00f,0xe12fff11};
 auto put=[&](unsigned off,unsigned w){for(unsigned j=0;j<4;++j)bytes[off+j]=static_cast<unsigned char>(w>>(8*j));};
 put(0,words[0]);for(unsigned i=1;i<13;++i)put(0xc0+(i-1)*4,words[i]);put(0xf4,0x03001000);put(0xf8,0x03002000); bytes.resize(0x104); put(0xfc,0x03007ffc);put(0x100,0x08000101);
 if(real_rom){auto rom=GbaRom::load(argument_path(argv[1]));require_target_rom(rom);bytes=rom.bytes();}
 if (real_rom && trace) std::cout << "Trace ROM SHA-256: " << mq3::sha256(bytes) << '\n';
 if (stage_script) {
     std::vector<std::uint8_t> serialized;
     serialized.reserve(stage_inputs.size() * 6u);
     for (const auto& [frame, keys] : stage_inputs) {
         for (unsigned shift : {0u, 8u, 16u, 24u})
             serialized.push_back(static_cast<std::uint8_t>(frame >> shift));
         serialized.push_back(static_cast<std::uint8_t>(keys));
         serialized.push_back(static_cast<std::uint8_t>(keys >> 8u));
     }
     std::cout << "Trace stage inputs SHA-256: " << mq3::sha256(serialized) << '\n';
 }
 m.attach_rom(bytes); std::vector<ir::BasicBlock> blocks;
 for(unsigned off:{0u,0xc0u,0xc4u,0xc8u,0xccu,0xd0u,0xd4u,0xd8u,0xdcu,0xe0u,0xe4u,0xe8u,0xecu}){auto pc=base+off;auto d=cpu::decode_arm(m.read32(pc).value,pc);ir::BasicBlock b;b.start=pc;b.end=pc+4;b.instructions={ir::lower(d)};blocks.push_back(b);}
 x64::PreparedProgram p(blocks,true);s.r[15]=base;auto r=p.run(s,(real_rom?base+0xb1c:base+0x100),13,&m);
 if(r.reason!=x64::StopReason::Exit||r.blocks!=13 || !(s.cpsr&32) || s.r[14]!=base+0xf0 || m.read32(0x03007ffc).value!=base+0x104||s.r[13]!=(real_rom?0x03007f00u:0x03001000u)||s.bank_sp_lr[2][0]!=(real_rom?0x03007fa0u:0x03002000u)||(s.cpsr&31)!=31)throw std::runtime_error("boot prefix mismatch");
 std::cout<<"Boot prefix passed: 13 instructions, PC="<<std::hex<<s.r[15]<<" SP="<<s.r[13]<<" IRQ SP="<<s.bank_sp_lr[2][0]<<'\n';
 if(real_rom){
 std::vector<ir::BasicBlock> thumb;
 for(unsigned off:{0xb1cu,0xb1eu,0xb60u,0xb62u,0xb64u,0xb66u}){auto pc=base+off; auto d=cpu::decode_thumb(m.read16(pc).value,pc,m.read16(pc+2).value); ir::BasicBlock b;b.start=pc;b.end=pc+d.size;b.isa=cpu::Isa::Thumb;b.instructions={ir::lower(d)};thumb.push_back(b);}
 x64::PreparedProgram t(thumb,true);auto rr=t.run(s,0xffffffffu,6,&m);
 if(s.r[15]!=0x08118d9cu || rr.blocks!=6 || s.r[13]!=0x03007ef0u || s.r[14]!=base+0xb6bu || s.r[0]!=255 || s.r[4]!=0 || m.read32(0x03007efc).value!=base+0xf0 || m.read32(0x03007ef8).value!=base+0xb23)throw std::runtime_error("Thumb boot mismatch");
 std::cout<<"Thumb prefix passed: 6 additional decoded operations, PC="<<std::hex<<s.r[15]<<" SP="<<s.r[13]<<'\n';
 std::vector<ir::BasicBlock> bios;
 for(unsigned pc:{0x08118d9cu,0x08118d9eu}) {auto d=cpu::decode_thumb(m.read16(pc).value,pc);ir::BasicBlock b;b.start=pc;b.end=pc+d.size;b.isa=cpu::Isa::Thumb;b.instructions={ir::lower(d)};bios.push_back(b);}
 x64::PreparedProgram bp(bios,true);auto br=bp.run(s,0x08000b6au,2,&m);
 if(br.reason!=x64::StopReason::Exit || br.blocks!=2 || s.r[15]!=0x08000b6au || s.r[13]!=0x03007ef0u || m.read32(0x03007ffc).value!=base+0x104 || m.read16(0x04000000).value!=0x80) throw std::runtime_error("BIOS return mismatch");
 std::cout<<"BIOS reset and return passed: 2 additional operations, PC="<<std::hex<<s.r[15]<<'\n';
#ifdef MQ3_SDL_WINDOW
 if (show_window) {
     const auto initial_memory = std::make_unique<cpu::GuestMemory>(m);
     const auto initial_state = s;
     auto window_probe = probe;
     for (;;) {
         std::optional<EepromFile> save;
         if (save_path) save.emplace(argument_path(save_path), m);
         const bool restart = trace_cartridge(s, m, std::nullopt, std::nullopt,
                                              std::nullopt,
                                              window_probe, budget, nullptr, nullptr,
                                              true, save ? &*save : nullptr);
         if (save) {
             const bool updated = save->flush(m);
             std::cout << "EEPROM total write requests: " << std::dec << m.eeprom_write_count()
                       << "; final flush " << (updated ? "updated file" : "no changes") << std::endl;
         }
         if (!restart) break;
         save.reset();
         m = *initial_memory;
         s = initial_state;
         window_probe = InputProbe::None;
         std::cout << "Game restarted from pause menu" << std::endl;
     }
 } else if (trace) trace_cartridge(s, m, watch, table, watch_pc,
                                  probe, budget, snapshot,
                                  stage_script ? &stage_inputs : nullptr,
                                  false, nullptr);
#else
 if (trace) trace_cartridge(s, m, watch, table, watch_pc,
                            probe, budget, snapshot,
                            stage_script ? &stage_inputs : nullptr);
#endif
 }
 return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}


#ifdef MQ3_RUNTIME_MODULE
#if defined(_WIN32)
#define MQ3_RUNTIME_EXPORT __declspec(dllexport)
#else
#define MQ3_RUNTIME_EXPORT __attribute__((visibility("default")))
#endif
extern "C" MQ3_RUNTIME_EXPORT int mq3_runtime_main(int argc, char** argv) {
    SDL_SetMainReady();
    const int result = run_runtime(argc, argv);
    std::cout.flush();
    std::cerr.flush();
    return result;
}
#endif
