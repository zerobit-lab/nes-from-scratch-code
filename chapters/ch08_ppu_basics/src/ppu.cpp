// PPU 実装（第 8〜10 章の簡易版: フレーム末まとめ描画）。docs/08〜10 参照。
#include "nes/ppu.hpp"

#include "nes/cpu.hpp"

namespace nes {

uint8_t Ppu::read(uint16_t addr) {
    uint16_t r = 0x2000 + (addr & 7);
    if (r == 0x2002) {  // PPUSTATUS
        uint8_t v = status_;
        status_ &= 0x7F;  // VBlank クリア
        w_ = false;       // w フラグもクリア
        return v;
    }
    if (r == 0x2004) {  // OAMDATA
        return oam_[oamaddr_];
    }
    if (r == 0x2007) {  // PPUDATA
        uint8_t v;
        if (vaddr_ < 0x3F00) {
            v = data_buffer_;  // 遅延読み出し
            data_buffer_ = ppu_bus_.read(vaddr_);
        } else {
            v = ppu_bus_.read(vaddr_);  // パレットだけ即時
            data_buffer_ = ppu_bus_.read(vaddr_ - 0x1000);  // 裏の NT をバッファへ
        }
        vaddr_ += (ctrl_ & 0x04) ? 32 : 1;
        return v;
    }
    return 0;
}

void Ppu::write(uint16_t addr, uint8_t value) {
    uint16_t r = 0x2000 + (addr & 7);
    switch (r) {
    case 0x2000:  // PPUCTRL
        ctrl_ = value;
        break;
    case 0x2001:  // PPUMASK
        mask_ = value;
        break;
    case 0x2003:  // OAMADDR
        oamaddr_ = value;
        break;
    case 0x2004:  // OAMDATA
        oam_[oamaddr_++] = value;
        break;
    case 0x2005:  // PPUSCROLL（1 回目 = X、2 回目 = Y）
        if (!w_) {
            scroll_x_ = value;
            w_ = true;
        } else {
            scroll_y_ = value;
            w_ = false;
        }
        break;
    case 0x2006:  // PPUADDR（1 回目 = 上位、2 回目 = 下位）
        if (!w_) {
            vaddr_ = (vaddr_ & 0x00FF) | ((value & 0x3F) << 8);
            w_ = true;
        } else {
            vaddr_ = (vaddr_ & 0xFF00) | value;
            w_ = false;
        }
        break;
    case 0x2007:  // PPUDATA
        ppu_bus_.write(vaddr_, value);
        vaddr_ += (ctrl_ & 0x04) ? 32 : 1;
        break;
    }
}

void Ppu::step() {
    if (scanline_ == 241 && dot_ == 1) {  // VBlank 開始
        status_ |= 0x80;
        if ((ctrl_ & 0x80) && cpu_) {
            cpu_->trigger_nmi();
        }
        frame_done_ = true;
    }
    if (scanline_ == 261 && dot_ == 1) {  // プリレンダ：フラグクリア
        status_ &= ~0xE0;  // VBlank, sprite 0 hit, overflow をクリア
    }
    // (描画は次章以降。この章では render_*_simple() は空実装)
    advance_dot();
}

void Ppu::advance_dot() {
    dot_++;
    if (dot_ > 340) {
        dot_ = 0;
        scanline_++;
        if (scanline_ > 261) {
            scanline_ = 0;
            odd_frame_ = !odd_frame_;
        }
    }
}

bool Ppu::frame_ready() {
    if (frame_done_) {
        frame_done_ = false;
        return true;
    }
    return false;
}

// ===== 第 8 章：骨組みのみ（描画なし）=====================================
// VBlank フラグと NMI だけを扱う。背景・スプライトはまだ描かない。

void Ppu::render_frame_simple() {}
void Ppu::render_sprites_simple() {}

}  // namespace nes
