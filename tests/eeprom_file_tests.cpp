#include "eeprom_file.hpp"
#include <array>
#include <iostream>
#include <random>

namespace fs = std::filesystem;

struct TestDirectory {
    fs::path path = fs::temp_directory_path() /
        ("mq3-eeprom-" + std::to_string(std::random_device{}()));
    TestDirectory() {
        if (!fs::create_directory(path)) throw std::runtime_error("Test directory exists");
    }
    ~TestDirectory() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
};

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

int main() try {
    TestDirectory temp;
    const auto path = temp.path / "test.sav";
    const auto filename = path.string();
    std::array<char, 512> small{};
    small[0] = 42;
    {
        std::ofstream output(path, std::ios::binary);
        output.write(small.data(), small.size());
    }

    mq3::cpu::GuestMemory memory;
    {
        EepromFile file(filename.c_str(), memory);
        auto image = memory.eeprom_image();
        require(image[0] == 42u && image[511] == 0u && image[512] == 0xFFu,
                "small file loads with erased extension");
        image[1] = 99u;
        memory.load_eeprom_image(image);
        file.flush(memory);
        require(fs::file_size(path) == 512u, "low-address writes preserve small format");
        image[512] = 7u;
        memory.load_eeprom_image(image);
        file.flush(memory);
        require(fs::file_size(path) == 8192u, "high-address writes expand the file");
        bool locked = false;
        try { EepromFile second(filename.c_str(), memory); }
        catch (const std::runtime_error&) { locked = true; }
        require(locked, "concurrent access is rejected");
    }
    mq3::cpu::GuestMemory loaded;
    {
        EepromFile file(filename.c_str(), loaded);
        require(loaded.eeprom_image() == memory.eeprom_image(), "expanded file reloads");
    }
    std::ofstream(path, std::ios::binary | std::ios::trunc).put('x');
    bool invalid = false;
    try { EepromFile file(filename.c_str(), loaded); }
    catch (const std::runtime_error&) { invalid = true; }
    require(invalid && fs::file_size(path) == 1u &&
            !fs::exists(temp.path / "test.sav.lock"), "invalid file is retained and unlocked");
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
