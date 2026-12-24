// Mapper 1 (MMC1)。docs/14 参照。
#include "nes/mapper.hpp"

#include "nes/serialize.hpp"

namespace nes {

class MMC1 : public Mapper {
public:
    explicit MMC1(Cartridge& c) : c_(c) {
        c.sram.resize(8 * 1024);  // $6000-$7FFF のセーブ/ワーク RAM
        if (c.chr_rom.empty()) {
            c.chr_ram.resize(8 * 1024);
        }
        prg_banks_ = c.prg_rom.size() / 0x4000;  // PRG 16KB バンク総数
        ctrl_ = 0x0C;  // 電源オン時は mode 3 (下位切替/上位固定)
    }

    uint8_t cpu_read(uint16_t a) override {
        if (a >= 0x6000 && a < 0x8000) {
            return c_.sram[a - 0x6000];  // カートリッジ上のセーブ/ワーク RAM
        }
        if (a >= 0x8000) {
            // モード依存の変換は map_prg に集約。ROM の大きさを超えた番号は先頭へ戻す
            return c_.prg_rom[map_prg(a) % c_.prg_rom.size()];
        }
        return 0;
    }

    void cpu_write(uint16_t a, uint8_t v) override {
        if (a >= 0x6000 && a < 0x8000) {
            c_.sram[a - 0x6000] = v;
            return;
        }
        if (a < 0x8000) {
            return;
        }
        if (v & 0x80) {  // bit7 付き write はシフトレジスタのリセット
            sr_ = 0x10;
            ctrl_ |= 0x0C;  // PRG モードも既定 (mode 3) に戻す
            return;
        }
        bool last = sr_ & 1;  // 番兵 bit が bit0 まで来ていれば今回が 5 回目
        sr_ = (sr_ >> 1) | ((v & 1) << 4);  // v の bit0 を上から詰める (LSB first)
        if (last) {
            uint8_t reg = (a >> 13) & 3;  // 5 回目のアドレスで書き込み先が決まる
            switch (reg) {
            case 0:  // $8000-$9FFF: control (ミラーリング + PRG/CHR モード)
                ctrl_ = sr_ & 0x1F;
                break;
            case 1:  // $A000-$BFFF: CHR バンク 0
                chr0_ = sr_ & 0x1F;
                break;
            case 2:  // $C000-$DFFF: CHR バンク 1
                chr1_ = sr_ & 0x1F;
                break;
            case 3:  // $E000-$FFFF: PRG バンク
                prg_ = sr_ & 0x0F;
                break;
            }
            sr_ = 0x10;  // 番兵を戻して次の 5 回計数へ
        }
    }

    uint8_t ppu_read(uint16_t a) override {
        uint32_t off = map_chr(a);
        if (!c_.chr_rom.empty()) {
            return c_.chr_rom[off % c_.chr_rom.size()];
        }
        return c_.chr_ram[off & 0x1FFF];  // CHR RAM 型は 8KB に丸めて参照
    }
    void ppu_write(uint16_t a, uint8_t v) override {
        if (c_.chr_rom.empty()) {
            c_.chr_ram[map_chr(a) & 0x1FFF] = v;  // CHR RAM 型のみ書き込み可
        }
    }

    // control の bit0-1 で 4 種を動的に切替（ヘッダの固定値は使わない）
    Mirroring mirroring() const override {
        switch (ctrl_ & 3) {
        case 0:
            return Mirroring::OneScreenLow;
        case 1:
            return Mirroring::OneScreenHigh;
        case 2:
            return Mirroring::Vertical;
        default:
            return Mirroring::Horizontal;
        }
    }

    // セーブステート（第 19 章）: シフトレジスタと 4 本の内部レジスタ
    void serialize(std::ostream& s) const override {
        wr_pod(s, sr_);
        wr_pod(s, ctrl_);
        wr_pod(s, chr0_);
        wr_pod(s, chr1_);
        wr_pod(s, prg_);
    }
    void deserialize(std::istream& s) override {
        rd_pod(s, sr_);
        rd_pod(s, ctrl_);
        rd_pod(s, chr0_);
        rd_pod(s, chr1_);
        rd_pod(s, prg_);
    }

private:
    // control の bit2-3 (PRG モード) に従い CPU アドレスを ROM オフセットへ変換
    uint32_t map_prg(uint16_t a) const {
        uint8_t mode = (ctrl_ >> 2) & 3;
        uint16_t off = a - 0x8000;
        uint8_t bank = prg_ & 0x0F;
        if (mode <= 1) {  // 32KB 切替
            uint32_t b = bank & 0xFE;  // 偶数バンク始まりで 16KB×2 を連続使用
            return b * 0x4000 + off;
        } else if (mode == 2) {  // 下位固定 / 上位切替
            if (off < 0x4000) {
                return 0 + off;  // $8000-: バンク 0 固定
            }
            return bank * 0x4000 + (off - 0x4000);
        } else {  // 下位切替 / 上位最終バンク固定
            if (off < 0x4000) {
                return bank * 0x4000 + off;
            }
            return (prg_banks_ - 1) * 0x4000 + (off - 0x4000);
        }
    }
    // control の bit4 (CHR モード) に従い PPU アドレスを変換
    uint32_t map_chr(uint16_t a) const {
        if (ctrl_ & 0x10) {  // 4KB × 2: chr0_/chr1_ を独立に選べる
            uint8_t b = (a < 0x1000) ? chr0_ : chr1_;
            return b * 0x1000 + (a & 0x0FFF);
        }
        uint8_t b = chr0_ & 0x1E;  // 8KB: 偶数バンク始まりで 4KB×2 を連続使用
        return b * 0x1000 + a;
    }

    Cartridge& c_;
    int prg_banks_ = 0;
    uint8_t sr_ = 0x10, ctrl_ = 0x0C;  // sr_ の 0x10 = 5 回計数用の番兵 bit
    uint8_t chr0_ = 0, chr1_ = 0, prg_ = 0;
};

std::unique_ptr<Mapper> make_mmc1(Cartridge& c) {
    return std::make_unique<MMC1>(c);
}

}  // namespace nes
