#include "eeprom_file.hpp"
#include <array>
#include <iostream>
#include <random>
#include <string_view>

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

int main(int argc, char** argv) try {
#ifdef _WIN32
    if (argc == 3 && std::string_view(argv[1]) == "--hold-save") {
        mq3::cpu::GuestMemory memory;
        EepromFile file(argv[2], memory);
        std::ofstream(std::string(argv[2]) + ".ready").put('x');
        Sleep(INFINITE);
        return 0;
    }
#endif
    TestDirectory temp;
    const auto path = temp.path / "test.sav";
    const auto filename = path.string();
    std::array<char, 512> small_bytes{};
    small_bytes[0] = 42;
    {
        std::ofstream output(path, std::ios::binary);
        output.write(small_bytes.data(), small_bytes.size());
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
#ifdef _WIN32
    // A legacy lock directory and an incomplete checkpoint must not block startup.
    const auto lock = temp.path / "test.sav.lock";
    fs::create_directory(lock);
    std::ofstream(lock / "save.tmp", std::ios::binary).put('x');
    {
        EepromFile file(path, loaded);
        require(loaded.eeprom_image() == memory.eeprom_image(), "stale lock reloads save");
    }
    require(!fs::exists(lock), "stale lock directory is cleaned after exit");

    // The OS must release an active lock even when the owner is killed.
    wchar_t module[MAX_PATH]{};
    require(GetModuleFileNameW(nullptr, module, MAX_PATH) != 0, "test executable path");
    std::wstring command = L"\"" + std::wstring(module) + L"\" --hold-save \"" + path.wstring() + L"\"";
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION child{};
    require(CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, 0,
                           nullptr, nullptr, &startup, &child) != 0, "start lock owner");
    const auto ready = path.string() + ".ready";
    for (unsigned attempt = 0; attempt < 500 && !fs::exists(ready); ++attempt) Sleep(10);
    const bool acquired = fs::exists(ready);
    bool child_locked = false;
    if (acquired) {
        try { EepromFile concurrent(path, loaded); }
        catch (const std::runtime_error&) { child_locked = true; }
    }
    const bool terminated = TerminateProcess(child.hProcess, 1) != 0;
    WaitForSingleObject(child.hProcess, INFINITE);
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    require(acquired && child_locked && terminated, "active child excludes concurrent save access");
    require(fs::exists(lock), "abnormal exit leaves lock directory");
    {
        EepromFile file(path, loaded);
        require(loaded.eeprom_image() == memory.eeprom_image(), "save reloads after abnormal exit");
    }
    require(!fs::exists(lock), "recovered lock directory is cleaned");
#endif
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
