#include "character_customization.hpp"
#include "guest_memory.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

using mq3::cpu::CharacterCustomization;
using mq3::cpu::GuestMemory;

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::uint64_t hash_tile(const std::uint8_t* bytes) {
    std::uint64_t value = 0xCBF29CE484222325ull;
    for (unsigned i = 0; i < 32; ++i) value = (value ^ bytes[i]) * 0x100000001B3ull;
    return value;
}

void test_renderer_is_opt_in() {
    GuestMemory memory;
    memory.write16(0x04000000u, 0x1000u); // mode 0 with OBJ
    memory.write16(0x05000202u, 0x001Fu); // red palette entry 1
    memory.write16(0x06010000u, 0x1111u); // visible pixels in tile 0
    memory.write16(0x06010020u, 0x2222u); // second distinct tile for identification
    memory.write16(0x07000000u, 0u);
    memory.write16(0x07000002u, 0u);
    memory.write16(0x07000004u, 0u);
    GuestMemory::VideoSnapshot snapshot{};
    memory.capture_video(snapshot);
    CharacterCustomization profile;
    auto& form = profile.forms[0];
    form.tile_hashes = {hash_tile(snapshot.vram.data() + 0x10000u),
                        hash_tile(snapshot.vram.data() + 0x10020u)};
    std::sort(form.tile_hashes.begin(), form.tile_hashes.end());
    form.color_mask = 1u << 1u;
    form.colors[1] = 0x7C00u; // blue
    require(profile.identify(snapshot.vram) == 0u, "synthetic form not identified");
    require(memory.render_frame()[0] == 0x001Fu, "default OBJ color changed");
    require(memory.render_frame(&profile)[0] == 0x7C00u, "custom OBJ color missing");
    require(profile.color(0u, 0x1000u, false, 1u, 0x001Fu) == 0x001Fu,
            "another palette bank was recolored");
    require(profile.color(0u, 64u, false, 1u, 0x001Fu) == 0x001Fu,
            "a non-player tile was recolored");
    form.color_mask = 0u;
    CharacterCustomization::SectorPixels pixels;
    pixels.fill(CharacterCustomization::kUnchanged);
    pixels[0] = 0x7C00u;
    form.sector_colors.emplace(hash_tile(snapshot.vram.data() + 0x10000u), pixels);
    require(profile.has_sector_colors(0u), "sector profile not detected");
    require(memory.render_frame(&profile)[0] == 0x7C00u, "selected OBJ pixel was not recolored");
    require(memory.render_frame(&profile)[1] == 0x001Fu,
            "neighboring pixel with the same palette index was recolored");
    require(memory.render_frame()[0] == 0x001Fu, "default OBJ color changed by sector profile");
    form.color_mask = 1u << 1u;
    form.colors[1] = 0x03E0u; // approximate fallback for other pixels using this index
    require(memory.render_frame(&profile)[0] == 0x7C00u,
            "reviewed sector lost priority over the shared palette fallback");
    require(memory.render_frame(&profile)[1] == 0x03E0u,
            "unmapped pixel did not receive the shared palette fallback");
    form.color_mask = 0u;
    memory.write16(0x07000002u, 0x1000u); // horizontal flip of 8x8 OBJ
    require(memory.render_frame(&profile)[7] == 0x7C00u,
            "sector pixel did not follow horizontally flipped tile");
    require(memory.render_frame(&profile)[6] == 0x001Fu,
            "unselected pixel changed after horizontal flip");
    memory.write16(0x07000002u, 0x2000u); // vertical flip of 8x8 OBJ
    require(memory.render_frame(&profile)[7u * GuestMemory::kScreenWidth] == 0x7C00u,
            "sector pixel did not follow vertically flipped tile");
    memory.write16(0x07000002u, 0x4000u); // 16x16 OBJ in 2D tile mapping
    memory.write16(0x06010400u, 0x1111u); // first tile of the second OBJ row
    memory.write16(0x06010402u, 0x1111u); // distinct tile fingerprint
    memory.capture_video(snapshot);
    form.sector_colors.emplace(hash_tile(snapshot.vram.data() + 0x10400u), pixels);
    require(memory.render_frame(&profile)[8u * GuestMemory::kScreenWidth] == 0x7C00u,
            "sector pixel in second OBJ tile row was not recolored");
    require(memory.render_frame(&profile)[8u * GuestMemory::kScreenWidth + 1u] == 0x001Fu,
            "neighboring pixel in second OBJ tile row changed");
}

void test_sector_flattens_shades_without_touching_other_pixels() {
    GuestMemory memory;
    memory.write16(0x04000000u, 0x1000u); // mode 0 with OBJ
    memory.write16(0x05000202u, 0x001Fu); // bright original shade
    memory.write16(0x05000204u, 0x0010u); // dark original shade
    memory.write16(0x05000206u, 0x7C00u); // separate neighboring detail
    memory.write16(0x06010000u, 0x0321u); // shades 1, 2, detail 3, transparent
    memory.write16(0x06010020u, 0x1111u); // second tile identifies the form
    for (unsigned slot = 0; slot < 128; ++slot)
        memory.write16(0x07000000u + slot * 8u, 0x0200u);
    memory.write16(0x07000000u, 0u);
    memory.write16(0x07000002u, 0u);
    memory.write16(0x07000004u, 0u);
    GuestMemory::VideoSnapshot snapshot{};
    memory.capture_video(snapshot);
    CharacterCustomization profile;
    auto& form = profile.forms[0];
    form.tile_hashes = {hash_tile(snapshot.vram.data() + 0x10000u),
                        hash_tile(snapshot.vram.data() + 0x10020u)};
    std::sort(form.tile_hashes.begin(), form.tile_hashes.end());
    CharacterCustomization::SectorPixels pixels;
    pixels.fill(CharacterCustomization::kUnchanged);
    pixels[0] = pixels[1] = 0x03E0u;
    form.sector_colors.emplace(hash_tile(snapshot.vram.data() + 0x10000u), pixels);
    const auto original = memory.render_frame();
    const auto recolored = memory.render_frame(&profile);
    require(original[0] == 0x001Fu && original[1] == 0x0010u,
            "synthetic original shades are wrong");
    require(recolored[0] == 0x03E0u && recolored[1] == 0x03E0u,
            "two shades in one sector did not receive the same color");
    require(recolored[2] == original[2] && recolored[3] == original[3],
            "neighboring detail or transparent pixel changed");
}

void write16(std::ostream& output, std::uint16_t value) {
    output.put(static_cast<char>(value));
    output.put(static_cast<char>(value >> 8u));
}

void write64(std::ostream& output, std::uint64_t value) {
    for (unsigned i = 0; i < 8; ++i) output.put(static_cast<char>(value >> (8u * i)));
}

void test_profile_loader() {
    const auto path = std::filesystem::temp_directory_path() / "mq3-character-profile-synthetic.dat";
    struct Remove { std::filesystem::path path; ~Remove() { std::error_code e; std::filesystem::remove(path, e); } } cleanup{path};
    {
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        output.write("MQ3MCL01", 8);
        constexpr char hash[] = "28ce9d2e800b54c0f6a580e2193c23f80b6e2567890bb9048901a3ff8f163d6c";
        const auto hex = [](char c) { return static_cast<unsigned>(c <= '9' ? c - '0' : c - 'a' + 10); };
        for (unsigned i = 0; i < 32; ++i) output.put(static_cast<char>((hex(hash[2 * i]) << 4) | hex(hash[2 * i + 1])));
        for (unsigned form = 0; form < 4; ++form) {
            write16(output, form == 0 ? 2u : 0u);
            if (form == 0) { write64(output, 1u); write64(output, 2u); }
            write16(output, form == 0 ? 2u : 0u);
            for (unsigned color = 0; color < 16; ++color) write16(output, color == 1 && form == 0 ? 0x7C00u : 0u);
        }
        require(output.good(), "could not write synthetic profile");
    }
    auto profile = CharacterCustomization::load(path);
    require(profile.forms[0].tile_hashes.size() == 2u, "profile hashes missing");
    require(profile.color(0u, 0u, false, 1u, 0u) == 0x7C00u, "profile color missing");
}

void test_sector_profile_loader() {
    const auto path = std::filesystem::temp_directory_path() / "mq3-character-sector-synthetic.dat";
    struct Remove { std::filesystem::path path; ~Remove() { std::error_code e; std::filesystem::remove(path, e); } } cleanup{path};
    const auto write_profile = [&](bool overlap) {
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        output.write("MQ3MCL02", 8);
        constexpr char hash[] = "28ce9d2e800b54c0f6a580e2193c23f80b6e2567890bb9048901a3ff8f163d6c";
        const auto hex = [](char c) { return static_cast<unsigned>(c <= '9' ? c - '0' : c - 'a' + 10); };
        for (unsigned i = 0; i < 32; ++i) output.put(static_cast<char>((hex(hash[2 * i]) << 4) | hex(hash[2 * i + 1])));
        for (unsigned form = 0; form < 4; ++form) {
            write16(output, form == 0 ? 2u : 0u);
            if (form == 0) { write64(output, 1u); write64(output, 2u); }
            write16(output, 0u);
            for (unsigned color = 0; color < 16; ++color) write16(output, 0u);
            write16(output, form == 0 ? 2u : 0u);
            if (form == 0) {
                write64(output, 1u); write64(output, 1u); write16(output, 0x03E0u);
                write64(output, 1u); write64(output, overlap ? 1u : 2u); write16(output, 0x7C00u);
            }
        }
        require(output.good(), "could not write synthetic sector profile");
    };
    write_profile(false);
    auto profile = CharacterCustomization::load(path);
    require(profile.sector_color(0u, 0u, false, 1u, 0u, 0x001Fu) == 0x03E0u,
            "first sector pixel missing");
    require(profile.sector_color(0u, 0u, false, 1u, 1u, 0x001Fu) == 0x7C00u,
            "second sector pixel missing");
    require(profile.sector_color(0u, 0u, false, 1u, 2u, 0x001Fu) == 0x001Fu,
            "unselected sector pixel changed");
    require(profile.sector_color(0u, 0x1000u, false, 1u, 0u, 0x001Fu) == 0x001Fu,
            "another OBJ palette bank was recolored");
    write_profile(true);
    bool rejected = false;
    try { (void)CharacterCustomization::load(path); }
    catch (const std::runtime_error&) { rejected = true; }
    require(rejected, "overlapping sector rules were accepted");
}

void benchmark_renderer() {
    GuestMemory memory;
    memory.write16(0x04000000u, 0x1000u);
    memory.write16(0x05000202u, 0x001Fu);
    for (unsigned tile : {0u, 1u, 32u, 33u})
        for (unsigned offset = 0; offset < 32u; offset += 2u)
            memory.write16(0x06010000u + tile * 32u + offset, 0x1111u);
    for (unsigned offset = 0; offset < 32u; offset += 2u)
        memory.write16(0x06010040u + offset, 0x2222u); // second fingerprint
    for (unsigned object = 0; object < 128; ++object)
        memory.write16(0x07000000u + object * 8u, 0x0200u);
    for (unsigned object = 0; object < 16; ++object) {
        const auto base = 0x07000000u + object * 8u;
        memory.write16(base, static_cast<std::uint16_t>((object / 8u) * 32u));
        memory.write16(base + 2u, static_cast<std::uint16_t>((object % 8u) * 24u | 0x4000u));
        memory.write16(base + 4u, 0u);
    }
    GuestMemory::VideoSnapshot snapshot{};
    memory.capture_video(snapshot);
    CharacterCustomization profile;
    auto& form = profile.forms[0];
    form.tile_hashes = {hash_tile(snapshot.vram.data() + 0x10000u),
                        hash_tile(snapshot.vram.data() + 0x10040u)};
    std::sort(form.tile_hashes.begin(), form.tile_hashes.end());
    require(profile.identify(snapshot.vram) == 0u, "benchmark form not identified");
    const auto measure = [&](const CharacterCustomization* selected) {
        std::uint64_t checksum{};
        for (unsigned i = 0; i < 25; ++i) checksum += memory.render_frame(selected)[i];
        const auto start = std::chrono::steady_clock::now();
        for (unsigned i = 0; i < 1000; ++i)
            checksum += memory.render_frame(selected)[(i * 17u) %
                                                       (GuestMemory::kScreenWidth * GuestMemory::kScreenHeight)];
        const auto elapsed = std::chrono::steady_clock::now() - start;
        return std::pair{std::chrono::duration<double, std::micro>(elapsed).count() / 1000.0,
                         checksum};
    };
    const auto no_profile = measure(nullptr);
    const auto palette_profile = measure(&profile);
    CharacterCustomization::SectorPixels pixels;
    pixels.fill(0x7C00u);
    form.sector_colors.emplace(hash_tile(snapshot.vram.data() + 0x10000u), pixels);
    const auto sector_profile = measure(&profile);
    std::cout << "synthetic OBJ compose microseconds/frame: no_profile=" << no_profile.first
              << " palette_profile=" << palette_profile.first
              << " sector_profile=" << sector_profile.first
              << " checksums=" << no_profile.second << ',' << palette_profile.second
              << ',' << sector_profile.second << '\n';
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 2 && std::string_view(argv[1]) == "--benchmark") {
            benchmark_renderer();
            return 0;
        }
        if (argc == 2) {
            const auto profile = CharacterCustomization::load(argv[1]);
            unsigned sector_tiles{};
            for (const auto& form : profile.forms)
                sector_tiles += static_cast<unsigned>(form.sector_colors.size());
            std::cout << "character profile loaded; sector tile rules: " << sector_tiles << '\n';
            return 0;
        }
        if (argc != 1) return 2;
        test_renderer_is_opt_in();
        test_sector_flattens_shades_without_touching_other_pixels();
        test_profile_loader();
        test_sector_profile_loader();
        std::cout << "character customization synthetic tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
