// Mapper 3 (CNROM)。docs/14 参照。
#include "nes/mapper.hpp"

#include "nes/serialize.hpp"

namespace nes {

class CNROM : public Mapper {
public:
    // PRG は NROM と同じ固定マップ（16KB カートはミラー）
    explicit CNROM(Cartridge& c)
        : c_(c), prg_mask_(c.prg_rom.size() == 0x4000 ? 0x3FFF : 0x7FFF) {}

    uint8_t cpu_read(uint16_t a) override {
        if (a >= 0x8000) {
            return c_.prg_rom[(a - 0x8000) & prg_mask_];  // PRG はバンク切替なし
        }
        return 0;
    }
    void cpu_write(uint16_t a, uint8_t v) override {
        if (a >= 0x8000) {
            chr_bank_ = v & 3;  // 下位 2bit が CHR バンク番号
        }
    }
    // CHR 8KB 窓を丸ごと chr_bank_ に差し替える
    uint8_t ppu_read(uint16_t a) override {
        // ROM の大きさを超えたバンク番号は先頭へ戻す
        return c_.chr_rom[(chr_bank_ * 0x2000 + (a & 0x1FFF)) % c_.chr_rom.size()];
    }
    void ppu_write(uint16_t, uint8_t) override {}  // CHR ROM 固定なので書き込みは無視
    Mirroring mirroring() const override { return c_.mirroring; }  // ヘッダの固定値のまま

    // セーブステート（第 19 章）: 可変状態は CHR バンク番号 1 つだけ
    void serialize(std::ostream& s) const override { wr_pod(s, chr_bank_); }
    void deserialize(std::istream& s) override { rd_pod(s, chr_bank_); }

private:
    Cartridge& c_;
    uint16_t prg_mask_;
    uint8_t chr_bank_ = 0;  // $0000-$1FFF に映す CHR 8KB バンク
};

std::unique_ptr<Mapper> make_cnrom(Cartridge& c) {
    return std::make_unique<CNROM>(c);
}

}  // namespace nes
