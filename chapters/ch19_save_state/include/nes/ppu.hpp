// 完成版 PPU ヘッダ（loopy + 走査線精度 + 色強調）。docs/08〜11 参照。
#pragma once
#include <array>
#include <cstdint>
#include <iosfwd>

#include "nes/ppu_bus.hpp"

namespace nes {

class Cpu;
class Mapper;

class Ppu {
public:
    explicit Ppu(Mapper& mapper) : ppu_bus_(mapper) {}
    void attach_cpu(Cpu* c) { cpu_ = c; }

    // CPU 側から呼ばれる
    uint8_t read(uint16_t addr);  // addr は $2000-$2007
    void write(uint16_t addr, uint8_t value);
    void dma_write(uint8_t off, uint8_t v) { oam_[off] = v; }
    uint8_t oam_addr() const { return oamaddr_; }

    // 1 PPU クロック進める
    void step();

    bool frame_ready();  // フレームが完成したら true (1 回だけ)
    const uint32_t* framebuffer() const { return fb_.data(); }

    void serialize(std::ostream& s) const;  // セーブステート（第 19 章）
    void deserialize(std::istream& s);

private:
    // 背景・スプライトのどちらかが有効か（描画の有無に使う。第 11 章で活躍）
    bool rendering_enabled() const { return (mask_ & 0x18) != 0; }
    uint32_t apply_emphasis(uint32_t argb) const;
    uint16_t bg_pt_base() const { return (ctrl_ & 0x10) ? 0x1000 : 0x0000; }

    void inc_x();
    void inc_y();
    void copy_x();
    void copy_y();
    void reload_shifters();
    void shift_bg();
    void evaluate_sprites();
    void render_pixel();
    void advance_dot();  // dot/scanline を 1 進める（step から呼ぶ）

    PpuBus ppu_bus_;  // PPU 専用バス（CHR/VRAM/パレット）
    Cpu* cpu_ = nullptr;

    uint8_t ctrl_ = 0, mask_ = 0, status_ = 0, oamaddr_ = 0;

    // loopy レジスタ（v/t/x/w。第 11 章）
    uint16_t v_ = 0, t_ = 0;
    uint8_t x_ = 0;
    bool w_ = false;
    uint8_t data_buffer_ = 0;  // PPUDATA の遅延読み出し用

    // タイミング（プリレンダー scanline から開始）
    int scanline_ = 261, dot_ = 0;
    bool odd_frame_ = false;

    // OAM（スプライト属性 256B）。CHR/VRAM/パレットは PpuBus が持つ
    std::array<uint8_t, 256> oam_{};

    // フェッチ中の一時バイトと背景シフトレジスタ
    uint8_t nt_byte_ = 0, at_byte_ = 0, bg_lo_ = 0, bg_hi_ = 0;
    uint16_t sr_pat_lo_ = 0, sr_pat_hi_ = 0, sr_at_lo_ = 0, sr_at_hi_ = 0;

    // この走査線に出すスプライト（secondary OAM、最大 8 個）
    std::array<uint8_t, 32> sec_oam_{};
    std::array<bool, 8> sec_is_zero_{};
    int sec_count_ = 0;

    // 出力
    std::array<uint32_t, 256 * 240> fb_{};
    bool frame_done_ = false;
};

extern const uint32_t kNesPalette[64];

}  // namespace nes
