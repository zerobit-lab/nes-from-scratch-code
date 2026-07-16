// Mapper 0 (NROM)。docs/13 参照。
#include "nes/mapper.hpp"

namespace nes {

class NROM : public Mapper {
public:
    // PRG 16KB のカートは prg_mask_ で $C000- を $8000- のミラーにする
    explicit NROM(Cartridge& c)
        : c_(c), prg_mask_(c.prg_rom.size() == 0x4000 ? 0x3FFF : 0x7FFF) {
        c.sram.resize(8 * 1024);  // $6000-$7FFF のセーブ/ワーク RAM
    }

    uint8_t cpu_read(uint16_t a) override {
        if (a >= 0x6000 && a < 0x8000) {
            return c_.sram[a - 0x6000];  // カートリッジ上のセーブ/ワーク RAM
        }
        if (a >= 0x8000) {
            return c_.prg_rom[(a - 0x8000) & prg_mask_];  // バンク切替なしの素通しマップ
        }
        return 0;
    }
    void cpu_write(uint16_t a, uint8_t v) override {
        if (a >= 0x6000 && a < 0x8000) {
            c_.sram[a - 0x6000] = v;  // 書けるのは SRAM だけ（ROM への write は無視）
        }
    }
    uint8_t ppu_read(uint16_t a) override {
        if (!c_.chr_rom.empty()) {
            return c_.chr_rom[a & 0x1FFF];  // CHR 8KB も素通しマップ
        }
        return c_.chr_ram[a & 0x1FFF];
    }
    void ppu_write(uint16_t a, uint8_t v) override {
        if (c_.chr_rom.empty()) {
            c_.chr_ram[a & 0x1FFF] = v;  // CHR RAM 型のみ書き込み可
        }
    }
    Mirroring mirroring() const override { return c_.mirroring; }  // ヘッダの固定値のまま

private:
    Cartridge& c_;
    uint16_t prg_mask_;
};

std::unique_ptr<Mapper> make_nrom(Cartridge& c) {
    return std::make_unique<NROM>(c);
}

}  // namespace nes
