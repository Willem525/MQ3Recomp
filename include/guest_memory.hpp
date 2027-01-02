#pragma once

#include <array>
#include <span>
#include <cstdint>
#include <optional>
#include <vector>

namespace mq3::cpu {

class CharacterCustomization;

// Deliberately small, checked RAM model for the current ARM reference subset.
// Optional read-only cartridge mapping; Full I/O semantics, BIOS, save memory and RAM mirrors are not mapped.
enum class MemoryError {
    None,
    UnmappedAddress,
};

template <typename T>
struct MemoryResult {
    T value{};
    MemoryError error{MemoryError::None};
    explicit operator bool() const noexcept { return error == MemoryError::None; }
};

class GuestMemory {
public:
    static constexpr std::uint32_t kEwramBase = 0x02000000u;
    static constexpr std::uint32_t kEwramSize = 0x00040000u; // 256 KiB
    static constexpr std::uint32_t kIwramBase = 0x03000000u;
    static constexpr std::uint32_t kIwramSize = 0x00008000u; // 32 KiB

    GuestMemory();
    // Host key mask in KEYINPUT bit order, with 1 for each pressed button.
    void set_pressed_keys(std::uint16_t pressed) noexcept;
    bool wait_for_vblank() noexcept;
    static constexpr unsigned kScreenWidth = 240u;
    static constexpr unsigned kScreenHeight = 160u;
    // Composites mode 0 text backgrounds and opaque sprites into native GBA BGR555 pixels.
    std::array<std::uint16_t, kScreenWidth * kScreenHeight> render_mode0() const;
    std::array<std::uint16_t, kScreenWidth * kScreenHeight> render_frame(
        const CharacterCustomization* customization = nullptr) const;
    using ScrollLines = std::array<std::array<std::uint16_t, 8>, kScreenHeight>;
    struct VideoWrites {
        std::uint64_t first_cycle{}, last_cycle{};
        std::uint32_t first_lcd_cycle{}, last_lcd_cycle{};
        std::uint32_t transfers{}, bytes{}, first_offset{}, end_offset{};
        std::uint32_t first_pc{}, last_pc{}, last_link{}, last_source{};
    };
    struct VideoTiming {
        std::uint64_t cycle{};
        // Background VRAM, object VRAM, and OAM, in that order.
        std::array<VideoWrites, 3> writes{};
    };
    VideoTiming take_video_timing() noexcept;
    void set_video_instruction(std::uint32_t pc, std::uint32_t link) noexcept {
        video_instruction_pc_ = pc;
        video_instruction_link_ = link;
    }
    struct VideoSnapshot {
        std::uint16_t scanline{}, keys{};
        std::uint8_t line_scroll_layers{}, hidden_text_layers{};
        std::array<std::uint8_t, 224> registers;
        std::array<std::uint8_t, 1024> attributes, palette;
        std::array<std::uint8_t, 98304> vram;
        ScrollLines line_scroll;
    };
    void capture_video(VideoSnapshot& snapshot) const noexcept;
    bool irq_pending() const noexcept {
        return (io_[0x208] & 1u) && ((io_[0x200] & io_[0x202]) || (io_[0x201] & io_[0x203] & 0x3Fu));
    }
    void advance_lcd(std::uint32_t cycles) noexcept;
    std::uint64_t lcd_frame_index() const noexcept { return lcd_frame_index_; }
    static constexpr int kAudioRate = 32768;
    std::span<const std::int16_t> audio_samples() const noexcept {
        return {audio_samples_.data(), audio_size_};
    }
    void clear_audio_samples() noexcept { audio_size_ = 0; }
    using EepromImage = std::array<std::uint8_t, 8192>;
    const EepromImage& eeprom_image() const noexcept { return eeprom_; }
    unsigned eeprom_write_count() const noexcept { return eeprom_write_count_; }
    void load_eeprom_image(const EepromImage& image) noexcept { eeprom_ = image; }
    void attach_bios(std::vector<std::uint8_t> bytes);
    void complete_bios_swi() noexcept;
    void update_bios_irq_latch(bool returning) noexcept;
    void reset_ram(unsigned flags) noexcept;
    void attach_rom(std::vector<std::uint8_t> bytes);

    MemoryResult<std::uint8_t> read8(std::uint32_t address) const noexcept;
    // Video byte stores may be replicated or ignored based on region and display mode.
    MemoryError write8(std::uint32_t address, std::uint8_t value) noexcept;
    // Checks a complete byte range before a multi-register transfer commits.
    bool copy_linear(std::uint32_t source, std::uint32_t destination, unsigned size) noexcept;
    bool contains_range(std::uint32_t address, std::uint32_t size, bool writable = false) const noexcept;
    // Halfword loads align down and rotate by 8 bits for odd addresses; stores align down.
    MemoryResult<std::uint16_t> read16(std::uint32_t address) const noexcept;
    MemoryError write16(std::uint32_t address, std::uint16_t value) noexcept;
    // ARM7TDMI word access behavior: loads align down then rotate right by
    // 8*(address&3); stores align the address down to a word boundary.
    MemoryResult<std::uint32_t> read32(std::uint32_t address) const noexcept;
    MemoryError write32(std::uint32_t address, std::uint32_t value) noexcept;

private:
    struct RegionView { const std::vector<std::uint8_t>* read{}; std::vector<std::uint8_t>* write{}; std::uint32_t offset{}; };
    RegionView locate(std::uint32_t address) noexcept;
    RegionView locate(std::uint32_t address) const noexcept;

    const std::uint8_t* linear_read(std::uint32_t aligned, unsigned size) const noexcept;
    bool is_eeprom(std::uint32_t address) const noexcept;
    MemoryError transfer_eeprom(std::uint32_t source, std::uint32_t destination,
                                unsigned count, unsigned source_mode, unsigned destination_mode) noexcept;
    EepromImage eeprom_;
    std::optional<unsigned> eeprom_read_block_;
    bool eeprom_detected_{};
    unsigned eeprom_write_count_{};
    MemoryError run_dma3() noexcept;
    MemoryError write_aligned(std::uint32_t address, std::uint32_t value, unsigned size) noexcept;

    bool trace_video_writes_{};
    VideoTiming video_timing_{};
    std::uint32_t video_instruction_pc_{}, video_instruction_link_{};
    void record_video_write(const RegionView& region, unsigned size, std::uint32_t source = 0) noexcept;

    struct AudioFifo {
        std::array<std::int8_t, 32> bytes{};
        unsigned head{}, size{};
        std::int8_t sample{};
    };
    struct AudioPulse {
        bool active{};
        unsigned volume{}, phase{};
        std::uint64_t phase_cycles{}, last_sample{}, length_end{}, envelope_tick{};
    };
    std::array<AudioPulse, 2> audio_pulse_{};
    void update_audio_pulses(unsigned offset, unsigned end) noexcept;
    int pulse_sample(unsigned channel, std::uint64_t cycle) noexcept;
    struct AudioWave {
        bool active{};
        unsigned position{};
        std::uint64_t cycles{}, last_sample{}, length_end{};
    };
    AudioWave audio_wave_{};
    AudioPulse audio_noise_{};
    unsigned noise_lfsr_{0x7FFFu};
    std::array<std::array<std::uint8_t, 16>, 2> wave_ram_{};
    unsigned wave_cpu_bank() const noexcept;
    void update_wave_noise(unsigned offset, unsigned end) noexcept;
    int wave_sample(std::uint64_t cycle) noexcept;
    int noise_sample(std::uint64_t cycle) noexcept;
    static void step_envelope(AudioPulse& pulse, unsigned envelope, std::uint64_t cycle) noexcept;
    struct AudioTimer { bool enabled{}; std::uint64_t deadline{}; };
    struct AudioDma { bool enabled{}; std::uint32_t source{}; };
    std::array<AudioFifo, 2> audio_fifo_{};
    std::array<AudioTimer, 2> audio_timers_{};
    std::array<AudioDma, 2> audio_dma_{};
    std::array<std::int16_t, 2048> audio_samples_{};
    std::size_t audio_size_{};
    std::uint64_t audio_cycles_{}, next_audio_sample_{512u}, next_audio_event_{~std::uint64_t{0}};
    void update_audio_io(unsigned offset, unsigned size) noexcept;
    void refill_audio_fifo(unsigned channel) noexcept;
    void advance_audio() noexcept;
    void update_audio_deadline() noexcept;
    void push_audio_byte(unsigned channel, std::uint8_t byte) noexcept;

    enum class TextScroll { registers, lines, hidden };
    TextScroll text_scroll_mode(unsigned layer, unsigned scroll_x, unsigned scroll_y) const noexcept;
    ScrollLines scanline_scroll_{}, frame_scroll_{};
    bool scanline_scroll_used_{}, frame_scroll_used_{}, hblank_scroll_dma_{};
    unsigned stale_scroll_layers_{}, captured_scroll_lines_{};
    std::uint64_t bg3_geometry_until_{}, bg3_recent_enable_until_{};
    void record_bg3_control_change(std::uint16_t before) noexcept;
    void begin_bg3_transition() noexcept;
    std::uint16_t bg3_transition_old_y_{};
    std::uint64_t bg3_transition_until_{};
    std::uint32_t hblank_source_{};
    std::uint64_t next_hblank_event_{960u};
    void update_hblank_dma() noexcept;
    void advance_hblank(std::uint32_t cycles) noexcept;

    static constexpr unsigned kFrameCycles = 1232u * 228u;
    std::uint32_t cycles_until_vblank() const noexcept;
    std::uint32_t lcd_cycle_{};
    std::uint64_t lcd_frame_index_{};
    void record_display_change(std::uint16_t before) noexcept;
    std::uint32_t bios_word(unsigned offset) const noexcept;
    std::vector<std::uint8_t> bios_;
    std::optional<std::uint32_t> bios_latch_;
    std::vector<std::uint8_t> rom_;
    std::vector<std::uint8_t> ewram_;
    std::vector<std::uint8_t> iwram_;
    std::vector<std::uint8_t> palette_, vram_, oam_, io_;
};

} // namespace mq3::cpu
