// 簡易 PPU ヘッダ（第 8〜10 章: フレーム末まとめ描画版）。第 11 章で完成版に置き換わる。
#pragma once
#include <array>
#include <cstdint>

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

private:
    // 背景・スプライトのどちらかが有効か（描画の有無に使う。第 11 章で活躍）
    bool rendering_enabled() const { return (mask_ & 0x18) != 0; }

    void advance_dot();  // dot/scanline を 1 進める（step から呼ぶ）

    // フレーム末でまとめて描く簡易レンダラ（第 9〜10 章で中身を実装する）
    void render_frame_simple();
    void render_sprites_simple();

    PpuBus ppu_bus_;  // PPU 専用バス（CHR/VRAM/パレット）
    Cpu* cpu_ = nullptr;

    uint8_t ctrl_ = 0, mask_ = 0, status_ = 0, oamaddr_ = 0;

    // VRAM アドレスと書き込みトグル。ここはひとまず動く最小限の仕組みで作り、
    // スクロールを扱う第 11 章で実機どおりの内部レジスタ（loopy）に置き換える
    uint16_t vaddr_ = 0;                   // $2006 で設定する VRAM アドレス
    bool w_ = false;                       // $2005/$2006 の 2 回書きトグル
    uint8_t scroll_x_ = 0, scroll_y_ = 0;  // $2005 の値（第 9〜10 章では未使用）
    uint8_t data_buffer_ = 0;              // PPUDATA の遅延読み出し用

    // タイミング（プリレンダー scanline から開始）
    int scanline_ = 261, dot_ = 0;
    bool odd_frame_ = false;

    // OAM（スプライト属性 256B）。CHR/VRAM/パレットは PpuBus が持つ
    std::array<uint8_t, 256> oam_{};

    // 出力
    std::array<uint32_t, 256 * 240> fb_{};
    // 背景が不透明か（スプライト優先度用、第 10 章で使用）
    [[maybe_unused]] std::array<uint8_t, 256 * 240> bg_opaque_{};
    bool frame_done_ = false;
};

extern const uint32_t kNesPalette[64];

}  // namespace nes
