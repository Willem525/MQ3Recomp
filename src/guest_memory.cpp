#include "guest_memory.hpp"
#include "character_customization.hpp"

#include <bit>
#include <cstring>
#include <algorithm>
#include <stdexcept>
#include <utility>

namespace mq3::cpu {

namespace {

bool is_keyinput(std::uint32_t address) noexcept {
    return (address & ~std::uint32_t{1}) == 0x04000130u;
}

std::uint32_t vram_offset(std::uint32_t address) noexcept {
    const auto offset = address & 0x1FFFFu;
    return offset < 0x18000u ? offset : offset - 0x8000u;
}

} // namespace

GuestMemory::GuestMemory() : ewram_(kEwramSize), iwram_(kIwramSize), palette_(1024), vram_(98304), oam_(1024), io_(1024) { set_pressed_keys(0u); eeprom_.fill(0xFFu); }
GuestMemory::TextScroll GuestMemory::text_scroll_mode(unsigned layer, unsigned scroll_x, unsigned scroll_y) const noexcept {
    const bool switching_map = layer == 3u && audio_cycles_ < bg3_transition_until_;
    if (switching_map && (scroll_y & 511u) == bg3_transition_old_y_) return TextScroll::hidden;
    const bool old_table = switching_map && (frame_scroll_.front()[7] & 511u) == bg3_transition_old_y_;
    if (!frame_scroll_used_ || (stale_scroll_layers_ & (1u << layer)) || old_table)
        return TextScroll::registers;

    // A flat profile can move with the current frame's objects once the
    // visible lines already sampled agree with the current registers.
    const unsigned x = layer * 2u;
    const auto same = [x](const auto& line, unsigned sx, unsigned sy) {
        return (line[x] & 511u) == (sx & 511u) && (line[x + 1u] & 511u) == (sy & 511u);
    };
    if (captured_scroll_lines_ && lcd_cycle_ < 159u * 1232u + 960u &&
        !same(frame_scroll_.front(), scroll_x, scroll_y)) {
        const auto old_x = frame_scroll_.front()[x];
        const auto old_y = frame_scroll_.front()[x + 1u];
        const bool old_flat = std::all_of(frame_scroll_.begin(), frame_scroll_.end(),
            [&](const auto& line) { return same(line, old_x, old_y); });
        const bool current_flat = std::all_of(scanline_scroll_.begin(), scanline_scroll_.begin() + captured_scroll_lines_,
            [&](const auto& line) { return same(line, scroll_x, scroll_y); });
        if (old_flat && current_flat) return TextScroll::registers;
    }
    return TextScroll::lines;
}

GuestMemory::VideoTiming GuestMemory::take_video_timing() noexcept {
    trace_video_writes_ = true;
    video_timing_.cycle = audio_cycles_;
    const auto result = video_timing_;
    video_timing_ = {};
    return result;
}

void GuestMemory::record_video_write(const RegionView& region, unsigned size, std::uint32_t source) noexcept {
    const auto note = [&](unsigned bank, unsigned offset, unsigned length) {
        auto& writes = video_timing_.writes[bank];
        if (!writes.transfers) {
            writes.first_cycle = audio_cycles_;
            writes.first_lcd_cycle = lcd_cycle_;
            writes.first_offset = offset;
            writes.first_pc = video_instruction_pc_;
        }
        writes.last_cycle = audio_cycles_;
        writes.last_lcd_cycle = lcd_cycle_;
        writes.last_pc = video_instruction_pc_;
        writes.last_link = video_instruction_link_;
        writes.last_source = source;
        writes.first_offset = std::min(writes.first_offset, offset);
        writes.end_offset = std::max(writes.end_offset, offset + length);
        ++writes.transfers;
        writes.bytes += length;
    };
    if (region.write == &oam_) {
        note(2u, region.offset, size);
    } else if (region.write == &vram_) {
        constexpr unsigned obj_base = 0x10000u;
        const unsigned bg_bytes = region.offset < obj_base ? std::min(size, obj_base - region.offset) : 0u;
        if (bg_bytes) note(0u, region.offset, bg_bytes);
        if (size > bg_bytes) note(1u, region.offset + bg_bytes - obj_base, size - bg_bytes);
    }
}

void GuestMemory::capture_video(VideoSnapshot& snapshot) const noexcept {
    snapshot.scanline = read16(0x04000006u).value;
    snapshot.keys = read16(0x04000130u).value;
    snapshot.line_scroll_layers = snapshot.hidden_text_layers = 0;
    for (unsigned layer = 0; layer < 4u; ++layer) {
        const auto mode = text_scroll_mode(layer, read16(0x04000010u + 4u * layer).value,
                                           read16(0x04000012u + 4u * layer).value);
        if (mode == TextScroll::lines) snapshot.line_scroll_layers |= std::uint8_t(1u << layer);
        if (mode == TextScroll::hidden) snapshot.hidden_text_layers |= std::uint8_t(1u << layer);
    }
    std::copy_n(io_.begin(), snapshot.registers.size(), snapshot.registers.begin());
    std::copy_n(oam_.begin(), snapshot.attributes.size(), snapshot.attributes.begin());
    std::copy_n(palette_.begin(), snapshot.palette.size(), snapshot.palette.begin());
    std::copy_n(vram_.begin(), snapshot.vram.size(), snapshot.vram.begin());
    snapshot.line_scroll = frame_scroll_;
}

std::array<std::uint16_t, GuestMemory::kScreenWidth * GuestMemory::kScreenHeight>
GuestMemory::render_mode0() const {
    const auto display = read16(0x04000000u).value;
    if ((display & 7u) && !(display & 0x80u)) throw std::runtime_error("Expected LCD mode 0");
    return render_frame();
}

std::array<std::uint16_t, GuestMemory::kScreenWidth * GuestMemory::kScreenHeight>
GuestMemory::render_frame(const CharacterCustomization* customization) const {
    std::array<std::uint16_t, kScreenWidth * kScreenHeight> frame;
    const auto dispcnt = read16(0x04000000u).value;
    if (dispcnt & 0x80u) {
        frame.fill(0x7FFFu);
        return frame;
    }
    const unsigned mode = dispcnt & 7u;
    const auto halfword = [](const auto& bytes, unsigned offset) {
        return unsigned(bytes[offset]) | (unsigned(bytes[offset + 1u]) << 8u);
    };
    const auto color = [&](unsigned index) { return halfword(palette_, index * 2u) & 0x7FFFu; };
    const auto blend_control = halfword(io_, 0x50u);
    const unsigned effect = (blend_control >> 6u) & 3u;
    const unsigned brightness = std::min(halfword(io_, 0x54u) & 31u, 16u);
    const auto shade = [&](unsigned rgb, unsigned layer) -> std::uint16_t {
        if (effect < 2u || !(blend_control & (1u << layer))) return static_cast<std::uint16_t>(rgb);
        unsigned result = 0;
        for (unsigned shift = 0; shift < 15u; shift += 5u) {
            const unsigned channel = (rgb >> shift) & 31u;
            const unsigned adjusted = effect == 2u ? channel + ((31u - channel) * brightness >> 4u)
                                                   : channel - (channel * brightness >> 4u);
            result |= adjusted << shift;
        }
        return static_cast<std::uint16_t>(result);
    };
    const auto coefficients = halfword(io_, 0x52u);
    const unsigned eva = std::min(coefficients & 31u, 16u);
    const unsigned evb = std::min((coefficients >> 8u) & 31u, 16u);
    // Store the raw color and layer of the uppermost background, independently of its effects.
    std::array<std::uint16_t, kScreenWidth * kScreenHeight> background;
    background.fill(static_cast<std::uint16_t>(color(0)));
    std::array<std::uint8_t, kScreenWidth * kScreenHeight> background_layer;
    background_layer.fill(5u);
    std::array<std::uint8_t, kScreenWidth * kScreenHeight> window_mask;
    const bool windows_enabled = (dispcnt & 0xE000u) != 0u;
    if (windows_enabled) {
        const auto includes = [](unsigned coordinate, unsigned bounds) {
            const unsigned start = bounds >> 8u, end = bounds & 255u;
            return start <= end ? (coordinate >= start && coordinate < end)
                                : (coordinate >= start || coordinate < end);
        };
        window_mask.fill(io_[0x4Au]);
        if ((dispcnt & 0x9000u) == 0x9000u) {
            constexpr unsigned widths[3][4]{{8,16,32,64}, {16,32,32,64}, {8,8,16,32}};
            constexpr unsigned heights[3][4]{{8,16,32,64}, {8,8,16,32}, {16,32,32,64}};
            for (unsigned object = 0; object < 128u; ++object) {
                const auto base = object * 8u;
                const auto attr0 = halfword(oam_, base);
                if (((attr0 >> 10u) & 3u) != 2u) continue;
                const auto attr1 = halfword(oam_, base + 2u);
                const auto attr2 = halfword(oam_, base + 4u);
                const unsigned shape = attr0 >> 14u;
                const bool affine = (attr0 & 0x0100u) != 0u;
                if (shape == 3u || (!affine && (attr0 & 0x0200u))) continue;
                const unsigned width = widths[shape][attr1 >> 14u];
                const unsigned height = heights[shape][attr1 >> 14u];
                const unsigned scale = affine && (attr0 & 0x0200u) ? 2u : 1u;
                const unsigned box_width = width * scale;
                const unsigned box_height = height * scale;
                const int x_origin = int(attr1 & 511u);
                const int y_origin = int(attr0 & 255u);
                const int left = x_origin >= int(kScreenWidth) ? x_origin - 512 : x_origin;
                const int top = y_origin + int(box_height) > 256 ? y_origin - 256 : y_origin;
                const int min_x = std::max(0, -left);
                const int max_x = std::min(int(box_width), int(kScreenWidth) - left);
                if (min_x >= max_x || top >= int(kScreenHeight)) continue;
                std::array<int, 4> matrix{};
                if (affine) {
                    const auto matrix_base = 6u + ((attr1 >> 9u) & 31u) * 32u;
                    for (unsigned i = 0; i < matrix.size(); ++i)
                        matrix[i] = std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(halfword(oam_, matrix_base + i * 8u)));
                }
                const bool color256 = (attr0 & 0x2000u) != 0u;
                const unsigned units = color256 ? 2u : 1u;
                unsigned start_tile = attr2 & 1023u;
                if (mode >= 3u && start_tile < 512u) continue;
                const bool linear = (dispcnt & 0x10u) != 0u;
                if (!linear && color256) start_tile &= ~1u;
                const unsigned stride = linear ? width / 8u * units : 32u;
                for (unsigned y = 0; y < box_height; ++y) {
                    const unsigned screen_y = (y_origin + y) & 255u;
                    if (screen_y >= kScreenHeight) continue;
                    for (int x = min_x; x < max_x; ++x) {
                        unsigned sx = unsigned(x), sy = y;
                        if (affine) {
                            const int dx = x - int(box_width / 2u);
                            const int dy = int(y) - int(box_height / 2u);
                            const int tx = ((matrix[0] * dx + matrix[1] * dy) >> 8) + int(width / 2u);
                            const int ty = ((matrix[2] * dx + matrix[3] * dy) >> 8) + int(height / 2u);
                            if (tx < 0 || ty < 0 || tx >= int(width) || ty >= int(height)) continue;
                            sx = static_cast<unsigned>(tx);
                            sy = static_cast<unsigned>(ty);
                        } else {
                            if (attr1 & 0x1000u) sx = width - 1u - unsigned(x);
                            if (attr1 & 0x2000u) sy = height - 1u - y;
                        }
                        const unsigned tile = (start_tile + sy / 8u * stride + sx / 8u * units) & 1023u;
                        const unsigned offset = tile * 32u +
                            (color256 ? (sy & 7u) * 8u + (sx & 7u) : (sy & 7u) * 4u + (sx & 7u) / 2u);
                        const unsigned byte = vram_[0x10000u + (offset & 0x7FFFu)];
                        const unsigned index = color256 ? byte : (byte >> ((sx & 1u) * 4u)) & 15u;
                        if (index) window_mask[screen_y * kScreenWidth + unsigned(left + x)] = io_[0x4Bu];
                    }
                }
            }
        }
        for (int window = 1; window >= 0; --window) {
            if (!(dispcnt & (0x2000u << window))) continue;
            const auto horizontal = halfword(io_, 0x40u + unsigned(window) * 2u);
            const auto vertical = halfword(io_, 0x44u + unsigned(window) * 2u);
            for (unsigned y = 0; y < kScreenHeight; ++y) {
                if (!includes(y, vertical)) continue;
                for (unsigned x = 0; x < kScreenWidth; ++x) {
                    if (includes(x, horizontal)) window_mask[y * kScreenWidth + x] = io_[0x48u + window];
                }
            }
        }
    }
    const auto visible = [&](unsigned layer, std::size_t pixel) {
        return !windows_enabled || (window_mask[pixel] & (1u << layer));
    };
    if (windows_enabled) {
        for (std::size_t pixel = 0; pixel < frame.size(); ++pixel)
            frame[pixel] = visible(5u, pixel) ? shade(color(0), 5u) : static_cast<std::uint16_t>(color(0));
    } else frame.fill(shade(color(0), 5u));
    const auto mix_alpha = [eva, evb](unsigned above, unsigned below) {
        unsigned mixed = 0;
        for (unsigned shift = 0; shift < 15u; shift += 5u) {
            const unsigned sum = ((above >> shift) & 31u) * eva + ((below >> shift) & 31u) * evb;
            mixed |= std::min(sum >> 4u, 31u) << shift;
        }
        return static_cast<std::uint16_t>(mixed);
    };
    const auto composite = [&](unsigned rgb, unsigned layer, std::size_t pixel, bool semi) {
        if (!visible(5u, pixel)) return static_cast<std::uint16_t>(rgb);
        if ((semi || (effect == 1u && (blend_control & (1u << layer)))) &&
            (blend_control & (0x100u << background_layer[pixel]))) {
            return mix_alpha(rgb, background[pixel]);
        }
        return semi ? static_cast<std::uint16_t>(rgb) : shade(rgb, layer);
    };
    std::array<std::uint8_t, kScreenWidth * kScreenHeight> priority_at;
    priority_at.fill(4u);
    std::array<std::uint8_t, kScreenWidth * kScreenHeight> second_priority;
    const bool blend_behind_bg = effect == 1u && (blend_control & 0x1000u) && (dispcnt & 0x1000u);
    const auto put_background = [&](unsigned rgb, unsigned layer, std::size_t pixel, unsigned priority) {
        frame[pixel] = composite(rgb, layer, pixel, false);
        background[pixel] = static_cast<std::uint16_t>(rgb);
        background_layer[pixel] = static_cast<std::uint8_t>(layer);
        if (blend_behind_bg) second_priority[pixel] = priority_at[pixel];
        priority_at[pixel] = static_cast<std::uint8_t>(priority);
    };
    if (mode >= 3u && mode <= 5u && (dispcnt & 0x400u)) {
        const unsigned width = mode == 5u ? 160u : kScreenWidth;
        const unsigned height = mode == 5u ? 128u : kScreenHeight;
        const unsigned page = mode != 3u && (dispcnt & 0x10u) ? 0xA000u : 0u;
        const auto priority = static_cast<std::uint8_t>(io_[0x0Cu] & 3u);
        for (unsigned y = 0; y < height; ++y) {
            for (unsigned x = 0; x < width; ++x) {
                const auto pixel = y * kScreenWidth + x;
                if (!visible(2u, pixel)) continue;
                const unsigned offset = y * width + x;
                if (mode == 4u && vram_[page + offset] == 0u) continue;
                const unsigned rgb = mode == 4u ? color(vram_[page + offset])
                                                : halfword(vram_, page + offset * 2u) & 0x7FFFu;
                put_background(rgb, 2u, pixel, priority);
            }
        }
    }

    const int last_tile_layer = mode == 1u ? 2 : mode <= 2u ? 3 : -1;
    const int first_tile_layer = mode == 2u ? 2 : 0;
    const auto signed_reference = [&](unsigned offset) {
        const auto value = halfword(io_, offset) | (halfword(io_, offset + 2u) << 16u);
        return std::bit_cast<std::int32_t>(value << 4u) >> 4;
    };
    for (int priority = 3; priority >= 0; --priority) {
        for (int layer = last_tile_layer; layer >= first_tile_layer; --layer) {
            if (!(dispcnt & (0x100u << layer))) continue;
            const auto control = read16(0x04000008u + 2u * layer).value;
            if ((control & 3u) != unsigned(priority)) continue;
            if (mode != 0u && layer >= 2) {
                const unsigned dimension = 128u << (control >> 14u);
                const unsigned map_base = ((control >> 8u) & 31u) * 2048u;
                const unsigned tile_base = ((control >> 2u) & 3u) * 16384u;
                const bool wrap = (control & 0x2000u) != 0u;
                const unsigned registers = 0x20u + unsigned(layer - 2) * 16u;
                const auto coefficient = [&](unsigned offset) {
                    return std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(halfword(io_, registers + offset)));
                };
                const int pa = coefficient(0), pb = coefficient(2), pc = coefficient(4), pd = coefficient(6);
                const int origin_x = signed_reference(registers + 8u);
                const int origin_y = signed_reference(registers + 12u);
                for (int y = 0; y < int(kScreenHeight); ++y) {
                    int tx = origin_x + pb * y, ty = origin_y + pd * y;
                    for (unsigned x = 0; x < kScreenWidth; ++x, tx += pa, ty += pc) {
                        const auto pixel = y * kScreenWidth + x;
                        if (!visible(unsigned(layer), pixel)) continue;
                        unsigned sx = static_cast<unsigned>(tx >> 8), sy = static_cast<unsigned>(ty >> 8);
                        if (!wrap && (sx >= dimension || sy >= dimension)) continue;
                        sx &= dimension - 1u;
                        sy &= dimension - 1u;
                        const unsigned map = map_base + sy / 8u * (dimension / 8u) + sx / 8u;
                        const unsigned tile = vram_[map & 0xFFFFu];
                        const unsigned address = tile_base + tile * 64u + (sy & 7u) * 8u + (sx & 7u);
                        const unsigned index = vram_[address & 0xFFFFu];
                        if (!index) continue;
                        put_background(color(index), unsigned(layer), pixel, unsigned(priority));
                    }
                }
                continue;
            }
            const unsigned width = (control & 0x4000u) ? 512u : 256u;
            const unsigned height = (control & 0x8000u) ? 512u : 256u;
            const unsigned scroll_x = read16(0x04000010u + 4u * layer).value;
            const unsigned scroll_y = read16(0x04000012u + 4u * layer).value;
            const unsigned map_base = ((control >> 8u) & 31u) * 2048u;
            const unsigned tile_base = ((control >> 2u) & 3u) * 16384u;
            const bool color256 = (control & 0x80u) != 0u;
            const auto scroll_mode = text_scroll_mode(unsigned(layer), scroll_x, scroll_y);
            if (scroll_mode == TextScroll::hidden) continue;
            const bool use_line_scroll = scroll_mode == TextScroll::lines;
            for (unsigned y = 0; y < kScreenHeight; ++y) {
                const unsigned line_x = use_line_scroll ? frame_scroll_[y][unsigned(layer) * 2u] : scroll_x;
                const unsigned line_y = use_line_scroll ? frame_scroll_[y][unsigned(layer) * 2u + 1u] : scroll_y;
                const unsigned sy = (y + line_y) & (height - 1u);
                const unsigned map_row = map_base + (sy >> 8u) * (width >> 8u) * 2048u +
                                         ((sy >> 3u) & 31u) * 64u;
                for (unsigned x = 0; x < kScreenWidth;) {
                    const unsigned sx = (x + line_x) & (width - 1u);
                    const unsigned first = sx & 7u;
                    const unsigned end = std::min(8u, first + kScreenWidth - x);
                    const unsigned entry = map_row + (sx >> 8u) * 2048u + ((sx >> 3u) & 31u) * 2u;
                    const auto tile = halfword(vram_, vram_offset(entry));
                    const unsigned py = (sy & 7u) ^ ((tile & 0x0800u) ? 7u : 0u);
                    const unsigned row = tile_base + (tile & 1023u) * (color256 ? 64u : 32u) +
                                         py * (color256 ? 8u : 4u);
                    if (row >= 0x10000u) {
                        x += end - first;
                        continue;
                    }
                    const unsigned flip = (tile & 0x0400u) ? 7u : 0u;
                    const unsigned palette_base = color256 ? 0u : (tile >> 12u) * 16u;
                    for (unsigned column = first; column < end; ++column, ++x) {
                        const auto pixel = y * kScreenWidth + x;
                        if (!visible(unsigned(layer), pixel)) continue;
                        const unsigned px = column ^ flip;
                        const unsigned index = color256 ? vram_[row + px]
                            : (vram_[row + px / 2u] >> ((px & 1u) * 4u)) & 15u;
                        if (!index) continue;
                        put_background(color(palette_base + index), unsigned(layer), pixel, unsigned(priority));
                    }
                }
            }
        }
    }
    if (!(dispcnt & 0x1000u)) return frame;

    std::array<std::uint8_t, kScreenWidth * kScreenHeight> obj_priority_at;
    obj_priority_at.fill(4u);
    std::array<std::uint64_t, 64> sector_tile_hashes{};
    const auto customized_form = customization
        ? customization->identify(std::span<const std::uint8_t>(vram_.data(), vram_.size()),
                                  &sector_tile_hashes)
        : std::nullopt;
    const bool sectorized = customized_form && customization->has_sector_colors(*customized_form);
    constexpr unsigned widths[3][4]{{8,16,32,64}, {16,32,32,64}, {8,8,16,32}};
    constexpr unsigned heights[3][4]{{8,16,32,64}, {8,8,16,32}, {16,32,32,64}};
    for (unsigned object = 0; object < 128u; ++object) {
        const auto base = object * 8u;
        const auto attr0 = halfword(oam_, base);
        const auto attr1 = halfword(oam_, base + 2u);
        const auto attr2 = halfword(oam_, base + 4u);
        const unsigned shape = attr0 >> 14u;
        const bool affine = (attr0 & 0x0100u) != 0u;
        const unsigned object_mode = (attr0 >> 10u) & 3u;
        if (shape == 3u || object_mode >= 2u || (!affine && (attr0 & 0x0200u))) continue;
        const unsigned width = widths[shape][attr1 >> 14u];
        const unsigned height = heights[shape][attr1 >> 14u];
        const unsigned scale = affine && (attr0 & 0x0200u) ? 2u : 1u;
        const unsigned box_width = width * scale;
        const unsigned box_height = height * scale;
        const int x_origin = int(attr1 & 511u);
        const int y_origin = int(attr0 & 255u);
        const int left = x_origin >= int(kScreenWidth) ? x_origin - 512 : x_origin;
        const int top = y_origin + int(box_height) > 256 ? y_origin - 256 : y_origin;
        const int min_x = std::max(0, -left), max_x = std::min(int(box_width), int(kScreenWidth) - left);
        if (min_x >= max_x || top >= int(kScreenHeight)) continue;
        std::array<int, 4> matrix{};
        if (affine) {
            const auto matrix_base = 6u + ((attr1 >> 9u) & 31u) * 32u;
            for (unsigned i = 0; i < matrix.size(); ++i)
                matrix[i] = std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(halfword(oam_, matrix_base + i * 8u)));
        }
        const bool color256 = (attr0 & 0x2000u) != 0u;
        const unsigned units = color256 ? 2u : 1u;
        unsigned start_tile = attr2 & 1023u;
        if (mode >= 3u && start_tile < 512u) continue;
        const bool linear = (dispcnt & 0x10u) != 0u;
        if (!linear && color256) start_tile &= ~1u;
        const unsigned stride = linear ? width / 8u * units : 32u;
        const unsigned sprite_priority = (attr2 >> 10u) & 3u;

        for (unsigned y = 0; y < box_height; ++y) {
            const unsigned screen_y = (y_origin + y) & 255u;
            if (screen_y >= kScreenHeight) continue;
            const unsigned row = screen_y * kScreenWidth;
            for (int x = min_x; x < max_x; ++x) {
                const auto pixel = row + unsigned(left + x);
                if (sprite_priority >= obj_priority_at[pixel] || !visible(4u, pixel)) continue;
                // Preserve the earlier OBJ's occlusion when a BG lies between
                // reversed OAM and OBJ priorities.
                if (obj_priority_at[pixel] < 4u && obj_priority_at[pixel] > priority_at[pixel]) continue;
                unsigned sx = unsigned(x);
                unsigned sy = y;
                if (affine) {
                    const int dx = int(x) - int(box_width / 2u);
                    const int dy = int(y) - int(box_height / 2u);
                    const int tx = ((matrix[0] * dx + matrix[1] * dy) >> 8) + int(width / 2u);
                    const int ty = ((matrix[2] * dx + matrix[3] * dy) >> 8) + int(height / 2u);
                    if (tx < 0 || ty < 0 || tx >= int(width) || ty >= int(height)) continue;
                    sx = static_cast<unsigned>(tx);
                    sy = static_cast<unsigned>(ty);
                } else {
                    if (attr1 & 0x1000u) sx = width - 1u - unsigned(x);
                    if (attr1 & 0x2000u) sy = height - 1u - y;
                }
                const unsigned tile = (start_tile + sy / 8u * stride + sx / 8u * units) & 1023u;
                const unsigned offset = 0x10000u + tile * 32u +
                    (color256 ? (sy & 7u) * 8u + (sx & 7u) : (sy & 7u) * 4u + (sx & 7u) / 2u);
                const unsigned byte = vram_[0x10000u + ((offset - 0x10000u) & 0x7FFFu)];
                const unsigned index = color256 ? byte : (byte >> ((sx & 1u) * 4u)) & 15u;
                if (!index) continue;
                const unsigned palette = color256 ? index : (attr2 >> 12u) * 16u + index;
                auto object_color = color(256u + palette);
                if (customized_form) {
                    object_color = customization->color(*customized_form, static_cast<std::uint16_t>(attr2),
                                                        color256, index, object_color);
                    if (sectorized && !color256 && (attr2 >> 12u) == 0u && (attr2 & 1023u) < 64u) {
                        const unsigned source_byte = (offset - 0x10000u) & 0x7FFFu;
                        const unsigned source_tile = source_byte / 32u;
                        if (source_tile < 64u) {
                            const unsigned source_pixel = (source_byte & 31u) * 2u + (sx & 1u);
                            object_color = customization->sector_color(
                                *customized_form, static_cast<std::uint16_t>(attr2), false,
                                sector_tile_hashes[source_tile], source_pixel, object_color);
                        }
                    }
                }
                if (sprite_priority <= priority_at[pixel]) {
                    frame[pixel] = composite(object_color, 4u, pixel, object_mode == 1u);
                } else if (blend_behind_bg && (blend_control & (1u << background_layer[pixel])) &&
                           visible(5u, pixel) && sprite_priority <= second_priority[pixel]) {
                    frame[pixel] = mix_alpha(background[pixel], object_color);
                }
                // Iteration in OAM order keeps the earlier sprite on ties.
                obj_priority_at[pixel] = static_cast<std::uint8_t>(sprite_priority);
            }
        }
    }
    return frame;
}

void GuestMemory::push_audio_byte(unsigned channel, std::uint8_t byte) noexcept {
    auto& fifo = audio_fifo_[channel];
    if (fifo.size == fifo.bytes.size()) return;
    fifo.bytes[(fifo.head + fifo.size) & 31u] = std::bit_cast<std::int8_t>(byte);
    ++fifo.size;
}

void GuestMemory::update_audio_pulses(unsigned offset, unsigned end) noexcept {
    if (!(io_[0x84] & 0x80u)) {
        audio_pulse_ = {};
        return;
    }
    for (unsigned channel = 0; channel < audio_pulse_.size(); ++channel) {
        const unsigned base = channel ? 0x68u : 0x62u;
        const unsigned frequency_reg = channel ? 0x6Cu : 0x64u;
        auto& pulse = audio_pulse_[channel];
        const unsigned envelope = io_[base + 1u];
        if (offset <= base + 1u && end > base + 1u && !(envelope & 0xF8u)) pulse.active = false;
        if (offset > frequency_reg + 1u || end <= frequency_reg + 1u || !(io_[frequency_reg + 1u] & 0x80u)) continue;
        io_[frequency_reg + 1u] &= 0x7Fu;
        pulse = {};
        pulse.active = (envelope & 0xF8u) != 0;
        pulse.volume = envelope >> 4u;
        pulse.last_sample = audio_cycles_;
        pulse.length_end = audio_cycles_ + (64u - (io_[base] & 63u)) * 65536u;
        pulse.envelope_tick = audio_cycles_ + (envelope & 7u) * 262144u;
    }
}

int GuestMemory::pulse_sample(unsigned channel, std::uint64_t cycle) noexcept {
    auto& pulse = audio_pulse_[channel];
    if (!pulse.active || cycle <= pulse.last_sample) return 0;
    const unsigned base = channel ? 0x68u : 0x62u;
    const unsigned frequency_reg = channel ? 0x6Cu : 0x64u;
    const unsigned control = io_[frequency_reg + 1u];
    if ((control & 0x40u) && cycle >= pulse.length_end) {
        pulse.active = false;
        return 0;
    }
    const unsigned envelope = io_[base + 1u];
    step_envelope(pulse, envelope, cycle);
    const unsigned frequency = unsigned(io_[frequency_reg]) | ((control & 7u) << 8u);
    const unsigned step_cycles = 16u * (2048u - frequency);
    pulse.phase_cycles += cycle - pulse.last_sample;
    pulse.last_sample = cycle;
    pulse.phase = (pulse.phase + static_cast<unsigned>(pulse.phase_cycles / step_cycles)) & 7u;
    pulse.phase_cycles %= step_cycles;
    constexpr unsigned duty_patterns[]{0x01u, 0x81u, 0x87u, 0x7Eu};
    const bool high = duty_patterns[io_[base] >> 6u] & (1u << pulse.phase);
    return high ? int(pulse.volume) : -int(pulse.volume);
}

void GuestMemory::step_envelope(AudioPulse& pulse, unsigned envelope, std::uint64_t cycle) noexcept {
    const unsigned envelope_period = (envelope & 7u) * 262144u;
    if (envelope_period && cycle >= pulse.envelope_tick) {
        const auto ticks = (cycle - pulse.envelope_tick) / envelope_period + 1u;
        pulse.envelope_tick += ticks * envelope_period;
        const int change = static_cast<int>(std::min(ticks, std::uint64_t{15}));
        pulse.volume = static_cast<unsigned>(std::clamp(int(pulse.volume) + ((envelope & 8u) ? change : -change), 0, 15));
    }
}

unsigned GuestMemory::wave_cpu_bank() const noexcept {
    const unsigned control = io_[0x70u];
    unsigned playing = (control >> 6u) & 1u;
    if ((control & 0x20u) && audio_wave_.active) playing ^= audio_wave_.position >> 5u;
    return playing ^ 1u;
}

void GuestMemory::update_wave_noise(unsigned offset, unsigned end) noexcept {
    const auto touches = [offset, end](unsigned reg) { return offset <= reg && end > reg; };
    for (unsigned reg = std::max(offset, 0x90u); reg < std::min(end, 0xA0u); ++reg)
        wave_ram_[wave_cpu_bank()][reg - 0x90u] = io_[reg];

    if (!(io_[0x84u] & 0x80u)) {
        audio_wave_ = {};
        audio_noise_ = {};
        return;
    }
    if (touches(0x70u) && !(io_[0x70u] & 0x80u)) audio_wave_.active = false;
    if (touches(0x75u) && (io_[0x75u] & 0x80u)) {
        io_[0x75u] &= 0x7Fu;
        audio_wave_ = {};
        audio_wave_.active = (io_[0x70u] & 0x80u) != 0;
        audio_wave_.last_sample = audio_cycles_;
        audio_wave_.length_end = audio_cycles_ + (256u - io_[0x72u]) * 65536u;
    }
    const unsigned envelope = io_[0x79u];
    if (touches(0x79u) && !(envelope & 0xF8u)) audio_noise_.active = false;
    if (touches(0x7Du) && (io_[0x7Du] & 0x80u)) {
        io_[0x7Du] &= 0x7Fu;
        audio_noise_ = {};
        audio_noise_.active = (envelope & 0xF8u) != 0;
        audio_noise_.volume = envelope >> 4u;
        audio_noise_.last_sample = audio_cycles_;
        audio_noise_.length_end = audio_cycles_ + (64u - (io_[0x78u] & 63u)) * 65536u;
        audio_noise_.envelope_tick = audio_cycles_ + (envelope & 7u) * 262144u;
        noise_lfsr_ = 0x7FFFu;
    }
}

int GuestMemory::wave_sample(std::uint64_t cycle) noexcept {
    auto& wave = audio_wave_;
    if (!wave.active || cycle <= wave.last_sample) return 0;
    if ((io_[0x75u] & 0x40u) && cycle >= wave.length_end) {
        wave.active = false;
        return 0;
    }
    const unsigned control = io_[0x70u];
    const unsigned frequency = unsigned(io_[0x74u]) | ((io_[0x75u] & 7u) << 8u);
    const unsigned period = 8u * (2048u - frequency);
    wave.cycles += cycle - wave.last_sample;
    wave.last_sample = cycle;
    wave.position = (wave.position + static_cast<unsigned>(wave.cycles / period)) & ((control & 0x20u) ? 63u : 31u);
    wave.cycles %= period;
    const unsigned bank = ((control >> 6u) & 1u) ^ (wave.position >> 5u);
    const unsigned byte = wave_ram_[bank][(wave.position & 31u) / 2u];
    const int sample = 2 * int((byte >> ((wave.position & 1u) ? 0u : 4u)) & 15u) - 15;
    constexpr int levels[]{0, 4, 2, 1};
    const unsigned volume = io_[0x73u];
    return sample * ((volume & 0x80u) ? 3 : levels[(volume >> 5u) & 3u]) / 4;
}

int GuestMemory::noise_sample(std::uint64_t cycle) noexcept {
    auto& noise = audio_noise_;
    if (!noise.active || cycle <= noise.last_sample) return 0;
    if ((io_[0x7Du] & 0x40u) && cycle >= noise.length_end) {
        noise.active = false;
        return 0;
    }
    step_envelope(noise, io_[0x79u], cycle);
    const unsigned control = io_[0x7Cu];
    const unsigned divisor = control & 7u;
    const unsigned period = (divisor ? 64u * divisor : 32u) << (control >> 4u);
    noise.phase_cycles += cycle - noise.last_sample;
    noise.last_sample = cycle;
    while (noise.phase_cycles >= period) {
        const unsigned feedback = (noise_lfsr_ ^ (noise_lfsr_ >> 1u)) & 1u;
        noise_lfsr_ = (noise_lfsr_ >> 1u) | (feedback << 14u);
        if (control & 8u) noise_lfsr_ = (noise_lfsr_ & ~64u) | (feedback << 6u);
        noise.phase_cycles -= period;
    }
    return (noise_lfsr_ & 1u) ? -int(noise.volume) : int(noise.volume);
}

void GuestMemory::update_audio_io(unsigned offset, unsigned size) noexcept {
    const unsigned end = offset + size;
    const auto touches = [offset, end](unsigned reg) { return offset <= reg && end > reg; };
    if (offset < 0x86u && end > 0x60u) update_audio_pulses(offset, end);
    if (offset < 0xA0u && end > 0x70u) update_wave_noise(offset, end);
    if (touches(0x83u)) {
        for (unsigned channel = 0; channel < 2u; ++channel) {
            if (io_[0x83u] & (8u << (4u * channel))) audio_fifo_[channel] = {};
        }
        io_[0x83u] &= 0x77u; // FIFO reset bits are write-only.
    }
    if (touches(0x84u) && next_audio_event_ == ~std::uint64_t{0} && (io_[0x84u] & 0x80u)) {
        next_audio_sample_ = audio_cycles_ + 512u;
        for (auto& timer : audio_timers_)
            timer.deadline = std::max(timer.deadline, audio_cycles_);
    }
    for (unsigned reg = std::max(offset, 0xA0u); reg < std::min(end, 0xA8u); ++reg)
        push_audio_byte((reg - 0xA0u) / 4u, io_[reg]);

    constexpr unsigned prescaler[]{1u, 64u, 256u, 1024u};
    for (unsigned i = 0; i < 2u; ++i) {
        const unsigned base = 0x100u + i * 4u;
        if (touches(base + 2u)) {
            auto& timer = audio_timers_[i];
            const unsigned control = io_[base + 2u];
            const bool enabled = (control & 0x80u) && (i == 0u || !(control & 4u));
            if (enabled && !timer.enabled) {
                const unsigned reload = unsigned(io_[base]) | (unsigned(io_[base + 1u]) << 8u);
                timer.deadline = audio_cycles_ + (65536u - reload) * prescaler[control & 3u];
            }
            timer.enabled = enabled;
        }
        const unsigned dma_base = 0xBCu + i * 12u;
        if (touches(dma_base + 11u)) {
            auto& dma = audio_dma_[i];
            const bool enabled = (io_[dma_base + 11u] & 0xB0u) == 0xB0u;
            if (enabled && !dma.enabled)
                dma.source = read32(0x04000000u + dma_base).value & 0x0FFFFFFCu;
            dma.enabled = enabled;
        }
    }
    if (touches(0x84u) || touches(0x102u) || touches(0x106u)) update_audio_deadline();
}

void GuestMemory::refill_audio_fifo(unsigned channel) noexcept {
    for (unsigned i = 0; i < 2u; ++i) {
        auto& dma = audio_dma_[i];
        if (!dma.enabled) continue;
        const unsigned base = 0xBCu + i * 12u;
        const auto destination = read32(0x04000000u + base + 4u).value & 0x07FFFFFCu;
        if (destination != 0x040000A0u + channel * 4u) continue;
        const unsigned mode = (io_[base + 10u] >> 7u) | ((io_[base + 11u] & 1u) << 1u);
        for (unsigned word = 0; word < 4u; ++word) {
            const auto data = read32(dma.source);
            for (unsigned byte = 0; byte < 4u; ++byte)
                push_audio_byte(channel, static_cast<std::uint8_t>(data.value >> (byte * 8u)));
            if (mode == 0u) dma.source = (dma.source + 4u) & 0x0FFFFFFCu;
            if (mode == 1u) dma.source = (dma.source - 4u) & 0x0FFFFFFCu;
        }
        if (io_[base + 11u] & 0x40u) io_[0x203] |= static_cast<std::uint8_t>(2u << i);
        if (!(io_[base + 11u] & 2u)) {
            io_[base + 11u] &= 0x7Fu;
            dma.enabled = false;
        }
        return;
    }
}

void GuestMemory::update_audio_deadline() noexcept {
    next_audio_event_ = ~std::uint64_t{0};
    if (!(io_[0x84u] & 0x80u)) return;
    next_audio_event_ = next_audio_sample_;
    for (const auto& timer : audio_timers_)
        if (timer.enabled) next_audio_event_ = std::min(next_audio_event_, timer.deadline);
}

void GuestMemory::advance_audio() noexcept {
    constexpr unsigned prescaler[]{1u, 64u, 256u, 1024u};
    const unsigned routing = io_[0x83u];
    for (;;) {
        auto next = next_audio_sample_;
        for (const auto& timer : audio_timers_)
            if (timer.enabled) next = std::min(next, timer.deadline);
        if (next > audio_cycles_) {
            next_audio_event_ = next;
            break;
        }
        for (unsigned i = 0; i < audio_timers_.size(); ++i) {
            auto& timer = audio_timers_[i];
            if (!timer.enabled || timer.deadline != next) continue;
            const unsigned reg = 0x100u + i * 4u;
            const unsigned reload = unsigned(io_[reg]) | (unsigned(io_[reg + 1u]) << 8u);
            if (io_[reg + 2u] & 0x40u) io_[0x202] |= static_cast<std::uint8_t>(8u << i);
            timer.deadline += (65536u - reload) * prescaler[io_[reg + 2u] & 3u];
            for (unsigned channel = 0; channel < audio_fifo_.size(); ++channel) {
                if (((routing >> (2u + 4u * channel)) & 1u) != i) continue;
                auto& fifo = audio_fifo_[channel];
                if (fifo.size) {
                    fifo.sample = fifo.bytes[fifo.head];
                    fifo.head = (fifo.head + 1u) & 31u;
                    --fifo.size;
                } else fifo.sample = 0;
                if (fifo.size <= 16u) refill_audio_fifo(channel);
            }
        }
        if (next != next_audio_sample_) continue;
        next_audio_sample_ += 512u;
        if (audio_size_ + 2u > audio_samples_.size()) continue;
        int left = 0, right = 0;
        for (unsigned channel = 0; channel < audio_fifo_.size(); ++channel) {
            const int sample = audio_fifo_[channel].sample * ((io_[0x82u] & (4u << channel)) ? 128 : 64);
            if (routing & (1u << (4u * channel))) right += sample;
            if (routing & (2u << (4u * channel))) left += sample;
        }
        const unsigned psg_routing = io_[0x81u];
        const unsigned psg_volume = io_[0x80u];
        const int psg_gain = 16 << std::min(unsigned(io_[0x82u] & 3u), 2u);
        const std::array psg_samples{pulse_sample(0, next), pulse_sample(1, next),
                                     wave_sample(next), noise_sample(next)};
        for (unsigned channel = 0; channel < psg_samples.size(); ++channel) {
            const int sample = psg_samples[channel] * psg_gain / 4;
            if (psg_routing & (1u << channel)) right += sample * int((psg_volume & 7u) + 1u);
            if (psg_routing & (16u << channel)) left += sample * int(((psg_volume >> 4u) & 7u) + 1u);
        }
        audio_samples_[audio_size_++] = static_cast<std::int16_t>(std::clamp(left, -32768, 32767));
        audio_samples_[audio_size_++] = static_cast<std::int16_t>(std::clamp(right, -32768, 32767));
    }
}

void GuestMemory::update_hblank_dma() noexcept {
    // DMA0 can update consecutive BG scroll registers in halfword or word mode.
    const auto control = read16(0x040000BAu).value;
    const unsigned width = (control & 0x0400u) ? 4u : 2u;
    const auto mask = 0x07FFFFFFu & ~(width - 1u);
    const auto destination = read32(0x040000B4u).value & mask;
    const unsigned count = read16(0x040000B8u).value & 0x3FFFu;
    const bool enabled = (control & 0xB1E0u) == 0xA060u &&
                         destination >= 0x04000010u && destination < 0x04000020u &&
                         count != 0u && count <= (0x04000020u - destination) / width;
    if (enabled && !hblank_scroll_dma_)
        hblank_source_ = read32(0x040000B0u).value & mask;
    hblank_scroll_dma_ = enabled;
}

void GuestMemory::advance_hblank(std::uint32_t cycles) noexcept {
    constexpr unsigned line_cycles = 1232u;
    constexpr unsigned hblank = 960u;
    const unsigned position = lcd_cycle_ % line_cycles;
    std::uint64_t offset = position < hblank ? hblank - position : line_cycles + hblank - position;
    unsigned line = (lcd_cycle_ / line_cycles + (position >= hblank)) % 228u;
    for (; offset <= cycles; offset += line_cycles, line = (line + 1u) % 228u) {
        if (line >= kScreenHeight) continue;
        if (line == 0u) {
            scanline_scroll_used_ = false;
            captured_scroll_lines_ = 0;
        }
        if (line == captured_scroll_lines_) ++captured_scroll_lines_;
        for (unsigned reg = 0; reg < 8u; ++reg) {
            const unsigned address = 0x10u + reg * 2u;
            scanline_scroll_[line][reg] = static_cast<std::uint16_t>(
                unsigned(io_[address]) | (unsigned(io_[address + 1u]) << 8u));
        }
        if (hblank_scroll_dma_) {
            const unsigned width = (io_[0xBB] & 4u) ? 4u : 2u;
            const auto mask = 0x07FFFFFFu & ~(width - 1u);
            const auto destination = read32(0x040000B4u).value & mask;
            const unsigned count = read16(0x040000B8u).value & 0x3FFFu;
            if (destination >= 0x04000010u && destination < 0x04000020u &&
                count != 0u && count <= (0x04000020u - destination) / width) {
                for (unsigned unit = 0; unit < count; ++unit) {
                    const auto target = destination + unit * width;
                    if (width == 4u) {
                        const auto value = read32(hblank_source_);
                        if (!value) break;
                        write32(target, value.value);
                    } else {
                        const auto value = read16(hblank_source_);
                        if (!value) break;
                        write16(target, value.value);
                    }
                    hblank_source_ = (hblank_source_ + width) & mask;
                    scanline_scroll_used_ = true;
                }
                if (io_[0xBB] & 0x40u) io_[0x203] |= 1u;
            }
            if (!(io_[0xBB] & 2u)) {
                io_[0xBB] &= 0x7Fu;
                hblank_scroll_dma_ = false;
            }
        }
        if (line == kScreenHeight - 1u) {
            if (scanline_scroll_used_) frame_scroll_ = scanline_scroll_;
            frame_scroll_used_ = scanline_scroll_used_;
            stale_scroll_layers_ = 0;
            captured_scroll_lines_ = 0;
            scanline_scroll_used_ = false;
        }
    }
    next_hblank_event_ = audio_cycles_ + offset;
}

void GuestMemory::advance_lcd(std::uint32_t cycles) noexcept {
    if ((hblank_scroll_dma_ || scanline_scroll_used_ || frame_scroll_used_) &&
        audio_cycles_ + cycles >= next_hblank_event_)
        advance_hblank(cycles);
    audio_cycles_ += cycles;
    if (audio_cycles_ >= next_audio_event_) advance_audio();
    if ((io_[4] & 8u) && cycles >= cycles_until_vblank())
        io_[0x202] |= 1u;
    const auto lcd_total = std::uint64_t(lcd_cycle_) + cycles;
    lcd_frame_index_ += lcd_total / kFrameCycles;
    lcd_cycle_ = static_cast<std::uint32_t>(lcd_total % kFrameCycles);
}

std::uint32_t GuestMemory::cycles_until_vblank() const noexcept {
    constexpr unsigned start = 160u * 1232u;
    return lcd_cycle_ < start ? start - lcd_cycle_ : kFrameCycles - lcd_cycle_ + start;
}

bool GuestMemory::wait_for_vblank() noexcept {
    if (!(io_[4] & 8u) || !(io_[0x200] & 1u)) return false;
    advance_lcd(cycles_until_vblank());
    // Leave IF pending so the dispatcher runs the game's VBlank IRQ handler.
    complete_bios_swi();
    return true;
}

void GuestMemory::set_pressed_keys(std::uint16_t pressed) noexcept {
    const auto keyinput = static_cast<std::uint16_t>(~pressed & 0x03FFu);
    io_[0x130] = static_cast<std::uint8_t>(keyinput);
    io_[0x131] = static_cast<std::uint8_t>(keyinput >> 8u);
}

void GuestMemory::reset_ram(unsigned flags) noexcept {
    if(flags&1) std::fill(ewram_.begin(),ewram_.end(),0);
    if(flags&2) std::fill(iwram_.begin(),iwram_.end()-0x200,0);
    if(flags&4) std::fill(palette_.begin(),palette_.end(),0);
    if(flags&8) std::fill(vram_.begin(),vram_.end(),0);
    if(flags&16) std::fill(oam_.begin(),oam_.end(),0);
    auto clear = [&](unsigned first, unsigned last) { std::fill(io_.begin()+first,io_.begin()+last,0); };
    if(flags&32) { clear(0x120,0x12c); clear(0x134,0x15c); io_[0x135]=0x80; }
    if (flags & 64u) {
        clear(0x60, 0xA8);
        audio_fifo_ = {};
        audio_pulse_ = {};
        audio_wave_ = {};
        audio_noise_ = {};
        wave_ram_ = {};
        clear_audio_samples();
    }
    if(flags&128) { clear(0,0x60); clear(0xb0,0x110); clear(0x132,0x134); clear(0x200,0x20c); }
    if (flags & 128u) {
        hblank_scroll_dma_ = scanline_scroll_used_ = frame_scroll_used_ = false;
        stale_scroll_layers_ = captured_scroll_lines_ = 0;
        bg3_geometry_until_ = bg3_recent_enable_until_ = bg3_transition_until_ = 0;
        audio_timers_ = {};
        audio_dma_ = {};
    }
    update_audio_deadline();
    io_[0]=0x80; io_[1]=0; // forced blank during BIOS reset

}
void GuestMemory::attach_bios(std::vector<std::uint8_t> bytes) {
    if (bytes.size() != 0x4000u) throw std::invalid_argument("Expected a 16 KiB GBA BIOS");
    bios_ = std::move(bytes);
    bios_latch_ = bios_word(0xE4u);
}

std::uint32_t GuestMemory::bios_word(unsigned offset) const noexcept {
    std::uint32_t word = 0;
    for (unsigned i = 0; i < 4u; ++i)
        word |= std::uint32_t(bios_[offset + i]) << (8u * i);
    return word;
}

void GuestMemory::complete_bios_swi() noexcept {
    bios_latch_ = bios_.empty() ? 0xE3A02004u : bios_word(0x190u);
}

void GuestMemory::update_bios_irq_latch(bool returning) noexcept {
    if (!bios_.empty()) bios_latch_ = bios_word(returning ? 0x144u : 0x13Cu);
}

void GuestMemory::attach_rom(std::vector<std::uint8_t> bytes) {
    if (bytes.empty() || bytes.size() > 0x02000000u) throw std::invalid_argument("Invalid ROM size");
    rom_ = std::move(bytes);
}

GuestMemory::RegionView GuestMemory::locate(std::uint32_t address) noexcept {
    if (address >= kEwramBase && address - kEwramBase < kEwramSize)
        return {&ewram_, &ewram_, address - kEwramBase};
    if (address >= kIwramBase && address - kIwramBase < kIwramSize)
        return {&iwram_, &iwram_, address - kIwramBase};
    if (address >= 0x04000000u && address < 0x04000400u) return {&io_, &io_, address - 0x04000000u};
    if (address >> 24u == 0x05u) return {&palette_, &palette_, address & 0x3FFu};
    if (address >> 24u == 0x06u) return {&vram_, &vram_, vram_offset(address)};
    if (address >> 24u == 0x07u) return {&oam_, &oam_, address & 0x3FFu};
    if (address >= 0x08000000u && address < 0x0e000000u) {
        auto offset = (address - 0x08000000u) & 0x01ffffffu;
        if (offset < rom_.size()) return {&rom_, nullptr, offset};
    }
    return {};
}

GuestMemory::RegionView GuestMemory::locate(std::uint32_t address) const noexcept {
    if (address >= kEwramBase && address - kEwramBase < kEwramSize)
        return {&ewram_, nullptr, address - kEwramBase};
    if (address >= kIwramBase && address - kIwramBase < kIwramSize)
        return {&iwram_, nullptr, address - kIwramBase};
    if (address >= 0x04000000u && address < 0x04000400u) return {&io_, nullptr, address - 0x04000000u};
    if (address >> 24u == 0x05u) return {&palette_, nullptr, address & 0x3FFu};
    if (address >> 24u == 0x06u) return {&vram_, nullptr, vram_offset(address)};
    if (address >> 24u == 0x07u) return {&oam_, nullptr, address & 0x3FFu};
    if (address >= 0x08000000u && address < 0x0e000000u) {
        auto offset = (address - 0x08000000u) & 0x01ffffffu;
        if (offset < rom_.size()) return {&rom_, nullptr, offset};
    }
    return {};
}

MemoryResult<std::uint8_t> GuestMemory::read8(std::uint32_t address) const noexcept {
    if ((io_[0x129] & 0x30u) == 0x20u && !(io_[0x135] & 0x80u)) {
        if (address >= 0x04000120u && address < 0x04000128u) return {0xFFu, MemoryError::None};
        if (address == 0x04000128u) return {static_cast<std::uint8_t>(io_[0x128] & 0xC3u), MemoryError::None};
    }
    if (eeprom_detected_ && is_eeprom(address))
        return {static_cast<std::uint8_t>((address & 1u) == 0u), MemoryError::None};
    if (address < 0x4000u && bios_latch_)
        return {static_cast<std::uint8_t>(*bios_latch_ >> ((address & 3u) * 8u)), MemoryError::None};
    if (address >= 0x04000004u && address <= 0x04000007u) {
        const auto line = static_cast<std::uint8_t>(lcd_cycle_ / 1232u);
        if (address == 0x04000006u) return {line, MemoryError::None};
        if (address == 0x04000007u) return {0u, MemoryError::None};
        if (address == 0x04000004u) {
            const unsigned status = (io_[4] & 0x38u) | unsigned(line >= 160u && line < 227u) |
                (unsigned(lcd_cycle_ % 1232u >= 1006u) << 1u) |
                (unsigned(line == io_[5]) << 2u);
            return {static_cast<std::uint8_t>(status), MemoryError::None};
        }
    }
    if (address >= 0x04000090u && address < 0x040000A0u)
        return {wave_ram_[wave_cpu_bank()][address - 0x04000090u], MemoryError::None};
    const auto region = locate(address);
    if (!region.read) return {0u, MemoryError::UnmappedAddress};
    return {(*region.read)[region.offset], MemoryError::None};
}

void GuestMemory::begin_bg3_transition() noexcept {
    bg3_transition_old_y_ = read16(0x0400001Eu).value & 511u;
    bg3_transition_until_ = audio_cycles_ + 2u * kFrameCycles;
}

void GuestMemory::record_bg3_control_change(std::uint16_t before) noexcept {
    constexpr unsigned map_geometry = 0xDF00u;
    if (!((before ^ read16(0x0400000Eu).value) & map_geometry)) return;
    bg3_geometry_until_ = audio_cycles_ + 5u * kFrameCycles;
    if (audio_cycles_ < bg3_recent_enable_until_ && !bg3_transition_until_)
        begin_bg3_transition();
}

void GuestMemory::record_display_change(std::uint16_t before) noexcept {
    const auto after = static_cast<std::uint16_t>(unsigned(io_[0]) | (unsigned(io_[1]) << 8u));
    if (before == after) return;
    // A newly enabled layer must not pair its current map with an older frame’s scroll.
    stale_scroll_layers_ |= ((~unsigned(before) & after) >> 8u) & 0xFu;
    constexpr unsigned bg3 = 0x0800u;
    if ((before ^ after) & bg3) {
        if (!(after & bg3)) {
            bg3_recent_enable_until_ = bg3_transition_until_ = 0;
        } else if (!(after & 7u)) {
            bg3_recent_enable_until_ = audio_cycles_ + kFrameCycles;
            if (audio_cycles_ < bg3_geometry_until_) begin_bg3_transition();
        }
    }
}

MemoryError GuestMemory::write8(std::uint32_t address, std::uint8_t value) noexcept {
    if (address < 0x4000u) return MemoryError::None; // Writes to the BIOS ROM have no effect.
    const auto region = locate(address);
    if (!region.write) return MemoryError::UnmappedAddress;
    if (region.write == &oam_) return MemoryError::None;
    if (region.write == &vram_) {
        const auto display_mode = io_[0] & 7u;
        const auto obj_start = display_mode >= 3u && display_mode <= 5u ? 0x14000u : 0x10000u;
        if (region.offset >= obj_start) return MemoryError::None;
    }
    if (region.write == &palette_ || region.write == &vram_) {
        return write16(address, static_cast<std::uint16_t>(value * 0x0101u));
    }
    if (address >= 0x04000000u && address <= 0x04000001u) {
        const auto before = read16(0x04000000u).value;
        (*region.write)[region.offset] = value;
        record_display_change(before);
        return MemoryError::None;
    }
    if (address == 0x0400000Eu || address == 0x0400000Fu) {
        const auto before = read16(0x0400000Eu).value;
        io_[region.offset] = value;
        record_bg3_control_change(before);
        return MemoryError::None;
    }
    if (address == 0x04000202u || address == 0x04000203u)
        io_[address - 0x04000000u] &= static_cast<std::uint8_t>(~value);
    else if (!is_keyinput(address))
        (*region.write)[region.offset] = value;
    if (region.write == &io_) update_audio_io(region.offset, 1u);
    if (address == 0x040000BBu) update_hblank_dma();
    if (address == 0x040000DFu) return run_dma3();
    return MemoryError::None;
}

bool GuestMemory::contains_range(std::uint32_t address, std::uint32_t size, bool writable) const noexcept {
    if (size == 0u) return true;
    const auto end = static_cast<std::uint64_t>(address) + size - 1u;
    if (end > 0xFFFFFFFFull) return false;
    if ((writable || bios_latch_) && end < 0x4000u) return true;
    // Cartridge regions are read-only.
    for (std::uint32_t i = 0; i < size; ++i) {
        const auto region = locate(address + i);
        if (!region.read || (writable && address + i >= 0x08000000u)) return false;
    }
    return true;
}


const std::uint8_t* GuestMemory::linear_read(std::uint32_t aligned, unsigned size) const noexcept {
    if (aligned - kEwramBase <= kEwramSize - size) return ewram_.data() + (aligned - kEwramBase);
    if (aligned - kIwramBase <= kIwramSize - size) return iwram_.data() + (aligned - kIwramBase);
    // 0x0D can decode EEPROM, so keep that region on the bus path.
    if (aligned - 0x08000000u < 0x05000000u) {
        const unsigned offset = (aligned - 0x08000000u) & 0x01FFFFFFu;
        if (offset + size <= rom_.size()) return rom_.data() + offset;
    }
    return nullptr;
}

MemoryResult<std::uint16_t> GuestMemory::read16(std::uint32_t address) const noexcept {
    const auto aligned = address & ~std::uint32_t{1};
    std::uint16_t value;
    if (const auto* data = linear_read(aligned, 2u)) {
        value = static_cast<std::uint16_t>(unsigned(data[0]) | (unsigned(data[1]) << 8u));
    } else {
        const auto lo = read8(aligned);
        const auto hi = read8(aligned + 1u);
        if (!lo || !hi) return {0u, MemoryError::UnmappedAddress};
        value = static_cast<std::uint16_t>(unsigned(lo.value) | (unsigned(hi.value) << 8u));
    }
    if ((address & 1u) != 0u) value = static_cast<std::uint16_t>((value >> 8u) | (value << 8u));
    return {value, MemoryError::None};
}

MemoryError GuestMemory::write16(std::uint32_t address, std::uint16_t value) noexcept {
    return write_aligned(address & ~std::uint32_t{1}, value, 2u);
}

MemoryResult<std::uint32_t> GuestMemory::read32(std::uint32_t address) const noexcept {
    const auto aligned = address & ~std::uint32_t{3};
    std::uint32_t value{};
    if (const auto* data = linear_read(aligned, 4u)) {
        for (unsigned i = 0; i < 4u; ++i) value |= std::uint32_t(data[i]) << (i * 8u);
    } else {
        for (unsigned i = 0; i < 4u; ++i) {
            const auto byte = read8(aligned + i);
            if (!byte) return {0u, byte.error};
            value |= std::uint32_t(byte.value) << (i * 8u);
        }
    }
    return {std::rotr(value, static_cast<int>((address & 3u) * 8u)), MemoryError::None};
}

MemoryError GuestMemory::write32(std::uint32_t address, std::uint32_t value) noexcept {
    return write_aligned(address & ~std::uint32_t{3}, value, 4u);
}

bool GuestMemory::is_eeprom(std::uint32_t address) const noexcept {
    return address >= (rom_.size() > 0x01000000u ? 0x0DFFFF00u : 0x0D000000u) &&
           address < 0x0E000000u;
}

MemoryError GuestMemory::transfer_eeprom(std::uint32_t source, std::uint32_t destination,
                                         unsigned count, unsigned source_mode,
                                         unsigned destination_mode) noexcept {
    constexpr auto error = MemoryError::UnmappedAddress;
    if (is_eeprom(source)) {
        if (!eeprom_read_block_ || count != 68u || source_mode == 1u || source_mode == 3u ||
            (destination_mode != 0u && destination_mode != 3u) ||
            destination < 0x02000000u || destination >= 0x04000000u ||
            !contains_range(destination, count * 2u, true)) return error;
        for (unsigned i = 0; i < count; ++i) {
            unsigned bit = 0;
            if (i >= 4u) {
                const auto offset = i - 4u;
                bit = (eeprom_[*eeprom_read_block_ * 8u + offset / 8u] >> (7u - offset % 8u)) & 1u;
            }
            write16(destination + 2u * i, static_cast<std::uint16_t>(bit));
        }
        eeprom_read_block_.reset();
        return MemoryError::None;
    }

    const bool read = count == 9u || count == 17u;
    if ((!read && count != 73u && count != 81u) || source_mode != 0u ||
        destination_mode == 1u || source < 0x02000000u || source >= 0x04000000u ||
        !contains_range(source, count * 2u)) return error;
    const auto bit = [&](unsigned i) { return read16(source + 2u * i).value & 1u; };
    if (bit(0) != 1u || bit(1) != unsigned(read)) return error;
    const unsigned address_bits = count == 9u || count == 73u ? 6u : 14u;
    unsigned block = 0;
    for (unsigned i = 0; i < address_bits; ++i) block = (block << 1u) | bit(i + 2u);
    block &= 1023u;
    eeprom_detected_ = true;
    if (read) {
        eeprom_read_block_ = block;
    } else {
        eeprom_read_block_.reset();
        ++eeprom_write_count_;
        for (unsigned byte = 0; byte < 8u; ++byte) {
            unsigned value = 0;
            for (unsigned digit = 0; digit < 8u; ++digit)
                value = (value << 1u) | bit(2u + address_bits + byte * 8u + digit);
            eeprom_[block * 8u + byte] = static_cast<std::uint8_t>(value);
        }
    }
    return MemoryError::None;
}

bool GuestMemory::copy_linear(std::uint32_t source, std::uint32_t destination, unsigned size) noexcept {
    // Keep bus semantics for I/O, EEPROM, bank crossings, and overlapping copies.
    if (source < 0x02000000u || (source >> 24u) == 4u || source >= 0x0D000000u ||
        size > 0x0D000000u - source || destination < 0x02000000u ||
        (destination >> 24u) == 4u) return false;
    const auto from = locate(source);
    const auto to = locate(destination);
    if (!from.read || !to.write || size > from.read->size() - from.offset ||
        size > to.write->size() - to.offset) return false;
    if (from.read == to.write && from.offset < to.offset + size && to.offset < from.offset + size)
        return false;
    std::memcpy(to.write->data() + to.offset, from.read->data() + from.offset, size);
    if (trace_video_writes_ && (to.write == &oam_ || to.write == &vram_)) record_video_write(to, size, source);
    return true;
}

MemoryError GuestMemory::run_dma3() noexcept {
    constexpr unsigned registers = 0x040000D4u;
    const auto control = read16(registers + 10u).value;
    if ((control & 0xB000u) != 0x8000u) return MemoryError::None;

    const unsigned width = (control & 0x0400u) ? 4u : 2u;
    const unsigned source_mode = (control >> 7u) & 3u;
    const unsigned destination_mode = (control >> 5u) & 3u;
    const auto source = read32(registers).value & (0x0FFFFFFFu & ~(width - 1u));
    const auto destination = read32(registers + 4u).value & (0x0FFFFFFFu & ~(width - 1u));
    const auto count_register = read16(registers + 8u).value;
    const unsigned count = count_register ? count_register : 65536u;
    const auto address_at = [width](std::uint32_t base, unsigned mode, unsigned index) {
        const auto offset = index * width;
        return mode == 2u ? base : mode == 1u ? base - offset : base + offset;
    };

    if (is_eeprom(source) || is_eeprom(destination)) {
        if (width != 2u || transfer_eeprom(source, destination, count, source_mode,
                                           destination_mode) != MemoryError::None)
            return MemoryError::UnmappedAddress;
    } else {
        if (source_mode == 3u) return MemoryError::UnmappedAddress;
        const bool copied = source_mode == 0u && (destination_mode == 0u || destination_mode == 3u) &&
                            copy_linear(source, destination, count * width);
        if (!copied) {
            for (unsigned i = 0; i < count; ++i) {
                const auto from = address_at(source, source_mode, i);
                const auto to = address_at(destination, destination_mode, i);
                // This subset handles RAM and video memory destinations.
                if (from < 0x02000000u || !contains_range(from, width) ||
                    to < 0x02000000u || (to >> 24u) == 4u || !contains_range(to, width, true))
                    return MemoryError::UnmappedAddress;
            }
            for (unsigned i = 0; i < count; ++i) {
                const auto from = address_at(source, source_mode, i);
                const auto to = address_at(destination, destination_mode, i);
                if (width == 4u) write32(to, read32(from).value);
                else write16(to, read16(from).value);
            }
        }
    }
    io_[0xDF] &= 0x7Fu;
    if (control & 0x4000u) io_[0x203] |= 8u;
    return MemoryError::None;
}

MemoryError GuestMemory::write_aligned(std::uint32_t address, std::uint32_t value,
                                       unsigned size) noexcept {
    if (address < 0x4000u) return MemoryError::None; // Writes to the BIOS ROM have no effect.
    const auto region = locate(address);
    if (!region.write || size > region.write->size() - region.offset)
        return MemoryError::UnmappedAddress;
    const auto display_before = address == 0x04000000u ? read16(address).value : std::uint16_t{};
    const bool writes_bg3_control = address == 0x0400000Eu || (address == 0x0400000Cu && size == 4u);
    const auto bg3_before = writes_bg3_control ? read16(0x0400000Eu).value : std::uint16_t{};
    for (unsigned i = 0; i < size; ++i) {
        if (address + i == 0x04000202u || address + i == 0x04000203u) {
            write8(address + i, static_cast<std::uint8_t>(value >> (i * 8u)));
            continue;
        }
        if (is_keyinput(address + i)) continue;
        (*region.write)[region.offset + i] = static_cast<std::uint8_t>(value >> (i * 8u));
    }
    if (trace_video_writes_ && (region.write == &oam_ || region.write == &vram_)) record_video_write(region, size);
    if (address == 0x04000000u) record_display_change(display_before);
    if (writes_bg3_control) record_bg3_control_change(bg3_before);
    if (region.write == &io_) update_audio_io(region.offset, size);
    if (address <= 0x040000BBu && address + size > 0x040000BBu) update_hblank_dma();
    if (address <= 0x040000DFu && address + size > 0x040000DFu) return run_dma3();
    return MemoryError::None;
}

} // namespace mq3::cpu
