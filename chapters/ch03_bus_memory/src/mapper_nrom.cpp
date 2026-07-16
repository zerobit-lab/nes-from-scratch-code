#include "nes/mapper.hpp"

namespace nes {

class NROM : public Mapper {
public:
    explicit NROM(Cartridge& c) : c_(c), prg_mask_(c.prg_rom.size() == 0x4000 ? 0x3FFF : 0x7FFF) {}

    uint8_t cpu_read(uint16_t a) override {
        if (a >= 0x8000) {
            return c_.prg_rom[(a - 0x8000) & prg_mask_];
        }
        return 0;
    }
    void cpu_write(uint16_t, uint8_t) override {}  // ROM なので無視

    // PPU 側は第 8 章以降で使う。とりあえず CHR をそのまま返す。
    uint8_t ppu_read(uint16_t a) override {
        if (!c_.chr_rom.empty()) {
            return c_.chr_rom[a & 0x1FFF];
        }
        return c_.chr_ram[a & 0x1FFF];
    }
    void ppu_write(uint16_t a, uint8_t v) override {
        if (c_.chr_rom.empty()) {
            c_.chr_ram[a & 0x1FFF] = v;
        }
    }
    Mirroring mirroring() const override { return c_.mirroring; }

private:
    Cartridge& c_;
    uint16_t prg_mask_;
};

std::unique_ptr<Mapper> Mapper::create(Cartridge& c) {
    // この章では mapper_id は見ず、一律 NROM として扱う。
    // 第 13 章で mapper_id ごとに分岐します。
    return std::make_unique<NROM>(c);
}

}  // namespace nes
