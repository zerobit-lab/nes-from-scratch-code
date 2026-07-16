#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace nes {

enum class Mirroring : uint8_t {
    Horizontal,
    Vertical,
    FourScreen,
    OneScreenLow,
    OneScreenHigh,
};

struct Cartridge {
    std::vector<uint8_t> prg_rom;
    std::vector<uint8_t> chr_rom;
    std::vector<uint8_t> chr_ram;
    std::vector<uint8_t> sram;
    int mapper_id = 0;
    Mirroring mirroring = Mirroring::Horizontal;
    bool has_battery = false;
    bool has_trainer = false;
    bool nes2 = false;

    static Cartridge load_ines(const std::string& path);
};

}  // namespace nes
