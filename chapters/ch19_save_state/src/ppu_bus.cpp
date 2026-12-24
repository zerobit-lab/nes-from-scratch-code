// PPU バス（$0000-$3FFF）: CHR/VRAM/パレットの読み書きとミラーリング。docs/08 参照。
#include "nes/ppu_bus.hpp"

#include "nes/mapper.hpp"
#include "nes/serialize.hpp"

namespace nes {

uint16_t PpuBus::mirror_nt(uint16_t a) {
    a &= 0x0FFF;  // $2000-$2FFF を 0-0xFFF に
    Mirroring m = mapper_.mirroring();
    int table = a / 0x400;
    int off = a & 0x3FF;
    int phys = 0;
    switch (m) {
    case Mirroring::Horizontal:
        phys = (table / 2);  // 0,0,1,1
        break;
    case Mirroring::Vertical:
        phys = (table & 1);  // 0,1,0,1
        break;
    case Mirroring::OneScreenLow:
        phys = 0;
        break;
    case Mirroring::OneScreenHigh:
        phys = 1;
        break;
    case Mirroring::FourScreen:
        phys = table;
        break;
    }
    return static_cast<uint16_t>(phys * 0x400 + off);
}

uint8_t PpuBus::read(uint16_t a) {
    a &= 0x3FFF;
    if (a < 0x2000) {
        return mapper_.ppu_read(a);  // CHR ROM/RAM
    }
    if (a < 0x3F00) {
        return vram_[mirror_nt(a) & 0x07FF];
    }
    // パレット
    uint16_t p = a & 0x1F;
    // $3F10/14/18/1C は $3F00/04/08/0C のミラー
    if ((p & 0x13) == 0x10) {
        p &= ~0x10;
    }
    return palette_[p];
}

void PpuBus::write(uint16_t a, uint8_t v) {
    a &= 0x3FFF;
    if (a < 0x2000) {
        mapper_.ppu_write(a, v);
        return;
    }
    if (a < 0x3F00) {
        vram_[mirror_nt(a) & 0x07FF] = v;
        return;
    }
    uint16_t p = a & 0x1F;
    if ((p & 0x13) == 0x10) {
        p &= ~0x10;
    }
    palette_[p] = v & 0x3F;
}

void PpuBus::on_a12_clock() {
    mapper_.on_a12_clock();  // MMC3 以外の Mapper では何も起きない
}

// ===== セーブステート（第 19 章）=====
void PpuBus::serialize(std::ostream& s) const {
    wr_pod(s, vram_);
    wr_pod(s, palette_);
}
void PpuBus::deserialize(std::istream& s) {
    rd_pod(s, vram_);
    rd_pod(s, palette_);
}

}  // namespace nes
