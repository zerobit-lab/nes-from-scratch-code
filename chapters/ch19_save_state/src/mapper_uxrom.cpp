// Mapper 2 (UxROM)。docs/14 参照。
#include "nes/mapper.hpp"

#include "nes/serialize.hpp"

namespace nes {

class UxROM : public Mapper {
public:
    explicit UxROM(Cartridge& c) : c_(c), banks_(c.prg_rom.size() / 0x4000) {
        if (c.chr_rom.empty()) {
            c.chr_ram.resize(8 * 1024);  // UxROM は通常 CHR RAM 型
        }
    }

    uint8_t cpu_read(uint16_t a) override {
        if (a < 0x8000) {
            return 0;
        }
        if (a < 0xC000) {
            return c_.prg_rom[bank_ * 0x4000 + (a - 0x8000)];  // 可変バンク窓
        }
        return c_.prg_rom[(banks_ - 1) * 0x4000 + (a - 0xC000)];  // 最終バンク固定窓
    }
    void cpu_write(uint16_t a, uint8_t v) override {
        if (a >= 0x8000) {
            bank_ = v & (banks_ - 1);  // 書いた値がそのまま PRG バンク番号
        }
    }
    uint8_t ppu_read(uint16_t a) override {
        if (!c_.chr_rom.empty()) {
            return c_.chr_rom[a & 0x1FFF];  // CHR はバンク切替なし
        }
        return c_.chr_ram[a & 0x1FFF];
    }
    void ppu_write(uint16_t a, uint8_t v) override {
        if (c_.chr_rom.empty()) {
            c_.chr_ram[a & 0x1FFF] = v;  // CHR RAM 型のみ書き込み可
        }
    }
    Mirroring mirroring() const override { return c_.mirroring; }  // ヘッダの固定値のまま

    // セーブステート（第 19 章）: 可変状態はバンク番号 1 つだけ
    void serialize(std::ostream& s) const override { wr_pod(s, bank_); }
    void deserialize(std::istream& s) override { rd_pod(s, bank_); }

private:
    Cartridge& c_;
    int banks_ = 0;     // PRG 16KB バンク総数
    uint8_t bank_ = 0;  // $8000- 窓に映すバンク番号
};

std::unique_ptr<Mapper> make_uxrom(Cartridge& c) {
    return std::make_unique<UxROM>(c);
}

}  // namespace nes
