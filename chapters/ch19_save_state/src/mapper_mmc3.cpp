// Mapper 4 (MMC3)。docs/14 参照。
#include "nes/mapper.hpp"

#include "nes/serialize.hpp"

namespace nes {

class MMC3 : public Mapper {
public:
    explicit MMC3(Cartridge& c) : c_(c) {
        c.sram.resize(8 * 1024);  // $6000-$7FFF のセーブ/ワーク RAM
        prg_banks_ = c.prg_rom.size() / 0x2000;
        if (c.chr_rom.empty()) {
            c.chr_ram.resize(8 * 1024);
        }
        chr_banks_ = c.chr_rom.empty() ? 8 : c.chr_rom.size() / 0x0400;
    }

    uint8_t cpu_read(uint16_t a) override {
        if (a >= 0x6000 && a < 0x8000) {
            return c_.sram[a - 0x6000];
        }
        if (a < 0x8000) {
            return 0;
        }
        int slot = (a - 0x8000) / 0x2000;
        int bank = prg_slot_[slot];
        return c_.prg_rom[(bank * 0x2000) + (a & 0x1FFF)];
    }
    void cpu_write(uint16_t a, uint8_t v) override {
        if (a >= 0x6000 && a < 0x8000) {
            c_.sram[a - 0x6000] = v;
            return;
        }
        if (a < 0x8000) {
            return;
        }
        switch (a & 0xE001) {
        case 0x8000:  // バンクセレクト: bit0-2=次に書き込む対象レジスタ, bit6=PRGモード, bit7=CHRモード
            bank_select_ = v;
            remap();  // モード変更を割当表に反映
            break;
        case 0x8001:  // バンクデータ: $8000 で選んだレジスタ R0-R7 にバンク番号を設定
            regs_[bank_select_ & 7] = v;
            remap();  // 新しいバンク番号を割当表に反映
            break;
        case 0xA000:  // ミラーリング切替: bit0 0=Vertical / 1=Horizontal
            mirror_v_ = v & 1;
            break;
        case 0xA001:  // PRG RAM プロテクト: 今回は使わない
            break;
        case 0xC000:  // IRQ ラッチ: カウンタのリロード値を設定
            irq_latch_ = v;
            break;
        case 0xC001:  // IRQ リロード: 次の A12 立ち上がりでラッチ値からリロード
            irq_reload_ = true;
            break;
        case 0xE000:  // IRQ 無効化: 以降の IRQ を抑止し、保留中の IRQ もクリア
            irq_enable_ = false;
            irq_pending_ = false;
            break;
        case 0xE001:  // IRQ 有効化
            irq_enable_ = true;
            break;
        }
    }
    // CHR 領域 $0000-$1FFF の読み出し。1KB×8 スロットに分割し、
    // chr_slot_ の割当表でバンク変換してから ROM/RAM を参照する
    uint8_t ppu_read(uint16_t a) override {
        clock_a12(a);  // CHR フェッチのたびに A12 を監視して IRQ カウンタを駆動
        int slot = (a >> 10) & 7;  // 1KB 単位のスロット番号 ($0000-→0, ..., $1C00-→7)
        uint32_t off = chr_slot_[slot] * 0x0400 + (a & 0x03FF);  // バンク番号×1KB + バンク内オフセット
        if (!c_.chr_rom.empty()) {
            return c_.chr_rom[off];  // CHR ROM 搭載カート
        }
        return c_.chr_ram[off & 0x1FFF];  // CHR RAM 型は 8KB に丸めて参照
    }
    // CHR 領域への書き込み。CHR ROM 搭載カートでは無視し、
    // CHR RAM 型のみ read と同じバンク変換で RAM に書き込む
    void ppu_write(uint16_t a, uint8_t v) override {
        if (c_.chr_rom.empty()) {
            int slot = (a >> 10) & 7;
            uint32_t off = chr_slot_[slot] * 0x0400 + (a & 0x03FF);
            c_.chr_ram[off & 0x1FFF] = v;
        }
    }
    Mirroring mirroring() const override {
        return mirror_v_ ? Mirroring::Horizontal : Mirroring::Vertical;
    }
    bool irq_pending() const override { return irq_pending_; }  // main が毎ステップ確認→CPUへIRQ
    void clear_irq() override { irq_pending_ = false; }  // CPUが割込受理→クリア

    // セーブステート（第 19 章）: バンク割当と IRQ カウンタの状態を全部流す
    void serialize(std::ostream& s) const override {
        wr_pod(s, bank_select_);
        wr_pod(s, regs_);
        wr_pod(s, prg_slot_);
        wr_pod(s, chr_slot_);
        wr_pod(s, mirror_v_);
        wr_pod(s, irq_latch_);
        wr_pod(s, irq_counter_);
        wr_pod(s, irq_reload_);
        wr_pod(s, irq_enable_);
        wr_pod(s, irq_pending_);
        wr_pod(s, last_a12_);
    }
    void deserialize(std::istream& s) override {
        rd_pod(s, bank_select_);
        rd_pod(s, regs_);
        rd_pod(s, prg_slot_);
        rd_pod(s, chr_slot_);
        rd_pod(s, mirror_v_);
        rd_pod(s, irq_latch_);
        rd_pod(s, irq_counter_);
        rd_pod(s, irq_reload_);
        rd_pod(s, irq_enable_);
        rd_pod(s, irq_pending_);
        rd_pod(s, last_a12_);
    }

private:
    // $8000/$8001 で設定された bank_select_ と regs_ から、
    // PRG (8KB×4) / CHR (1KB×8) 各スロットのバンク割当表を作り直す
    void remap() {
        bool prg_swap = bank_select_ & 0x40;  // bit6: $8000 と $C000 の割当を交換
        bool chr_swap = bank_select_ & 0x80;  // bit7: CHR の前半/後半を交換
        int last = prg_banks_ - 1;  // 最終 8KB バンク番号
        if (!prg_swap) {
            prg_slot_[0] = regs_[6] & (prg_banks_ - 1);  // $8000-: R6 で可変
            prg_slot_[2] = last - 1;  // $C000-: 最後から 2 番目に固定
        } else {
            prg_slot_[0] = last - 1;  // $8000-: 最後から 2 番目に固定
            prg_slot_[2] = regs_[6] & (prg_banks_ - 1);  // $C000-: R6 で可変
        }
        prg_slot_[1] = regs_[7] & (prg_banks_ - 1);  // $A000-: R7 で常に可変
        prg_slot_[3] = last;  // $E000-: 常に最終バンク（割込ベクタを保持）

        if (!chr_swap) {
            // R0/R1 は 2KB 単位（偶数・奇数ペア）→ $0000-、R2-R5 は 1KB 単位 → $1000-
            chr_slot_[0] = regs_[0] & ~1;
            chr_slot_[1] = regs_[0] | 1;
            chr_slot_[2] = regs_[1] & ~1;
            chr_slot_[3] = regs_[1] | 1;
            chr_slot_[4] = regs_[2];
            chr_slot_[5] = regs_[3];
            chr_slot_[6] = regs_[4];
            chr_slot_[7] = regs_[5];
        } else {
            // 交換モード: R2-R5 → $0000-、R0/R1 の 2KB ペア → $1000-
            chr_slot_[0] = regs_[2];
            chr_slot_[1] = regs_[3];
            chr_slot_[2] = regs_[4];
            chr_slot_[3] = regs_[5];
            chr_slot_[4] = regs_[0] & ~1;
            chr_slot_[5] = regs_[0] | 1;
            chr_slot_[6] = regs_[1] & ~1;
            chr_slot_[7] = regs_[1] | 1;
        }
    }
    // PPU アドレス線 A12 (bit12) の 0→1 立ち上がりで IRQ カウンタを進める。
    // BG=$0xxx / スプライト=$1xxx の構成なら描画中 1 スキャンラインに 1 回
    // 立ち上がるため、ライン単位のカウンタとして働く
    void clock_a12(uint16_t a) {
        bool a12 = a & 0x1000;
        if (a12 && !last_a12_) {  // 立ち上がりエッジのみ処理
            if (irq_counter_ == 0 || irq_reload_) {
                irq_counter_ = irq_latch_;  // $C000 のラッチ値をリロード
                irq_reload_ = false;
            } else {
                irq_counter_--;
            }
            if (irq_counter_ == 0 && irq_enable_) {
                irq_pending_ = true;  // 0になった→IRQ要求。実際の差替はゲームのIRQハンドラが行う
            }
        }
        last_a12_ = a12;  // 次回のエッジ検出用に保存
    }

    Cartridge& c_;
    int prg_banks_ = 0, chr_banks_ = 0;
    uint8_t bank_select_ = 0;
    uint8_t regs_[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    int prg_slot_[4] = {0, 1, 0, 0};
    int chr_slot_[8] = {0, 1, 2, 3, 4, 5, 6, 7};
    bool mirror_v_ = false;
    uint8_t irq_latch_ = 0, irq_counter_ = 0;
    bool irq_reload_ = false, irq_enable_ = false, irq_pending_ = false;
    bool last_a12_ = false;
};

std::unique_ptr<Mapper> make_mmc3(Cartridge& c) {
    return std::make_unique<MMC3>(c);
}

}  // namespace nes
