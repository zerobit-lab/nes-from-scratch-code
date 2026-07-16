#include "nes/cartridge.hpp"

#include <fstream>
#include <stdexcept>

namespace nes {

Cartridge Cartridge::load_ines(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        throw std::runtime_error("cannot open ROM: " + path);
    }

    uint8_t h[16];
    f.read(reinterpret_cast<char*>(h), 16);
    if (f.gcount() != 16 || h[0] != 'N' || h[1] != 'E' || h[2] != 'S' || h[3] != 0x1A) {
        throw std::runtime_error("not an iNES ROM");
    }

    Cartridge c;
    int prg_banks = h[4];
    int chr_banks = h[5];
    uint8_t flag6 = h[6];
    uint8_t flag7 = h[7];

    c.has_trainer = flag6 & 0x04;
    c.has_battery = flag6 & 0x02;
    bool four_screen = flag6 & 0x08;
    bool vmirror = flag6 & 0x01;

    if (four_screen) {
        c.mirroring = Mirroring::FourScreen;
    } else if (vmirror) {
        c.mirroring = Mirroring::Vertical;
    } else {
        c.mirroring = Mirroring::Horizontal;
    }

    c.mapper_id = (flag6 >> 4) | (flag7 & 0xF0);
    c.nes2 = (flag7 & 0x0C) == 0x08;

    if (c.has_trainer) {
        f.seekg(512, std::ios::cur);
    }

    c.prg_rom.resize(prg_banks * 16 * 1024);
    f.read(reinterpret_cast<char*>(c.prg_rom.data()), static_cast<std::streamsize>(c.prg_rom.size()));

    if (chr_banks > 0) {
        c.chr_rom.resize(chr_banks * 8 * 1024);
        f.read(reinterpret_cast<char*>(c.chr_rom.data()), static_cast<std::streamsize>(c.chr_rom.size()));
    } else {
        c.chr_ram.resize(8 * 1024);
    }
    return c;
}

}  // namespace nes
