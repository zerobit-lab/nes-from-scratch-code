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
        if (rendering_enabled()) {
            render_frame_simple();
        }
        status_ |= 0x80;
        if ((ctrl_ & 0x80) && cpu_) {
            cpu_->trigger_nmi();
        }
        frame_done_ = true;
    }
    if (scanline_ == 261 && dot_ == 1) {  // プリレンダ：フラグクリア
        status_ &= ~0xE0;  // VBlank, sprite 0 hit, overflow をクリア
    }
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

// ===== 第 9 章：背景のフレーム末まとめ描画 ================================

void Ppu::render_frame_simple() {
    uint16_t bg_pt = (ctrl_ & 0x10) ? 0x1000 : 0x0000;
    uint16_t nt_base = 0x2000 + ((ctrl_ & 3) * 0x400);

    for (int ty = 0; ty < 30; ty++) {
        for (int tx = 0; tx < 32; tx++) {
            uint8_t tile = ppu_bus_.read(nt_base + ty * 32 + tx);
            uint16_t at_addr = nt_base + 0x3C0 + (ty / 4) * 8 + (tx / 4);
            uint8_t attr = ppu_bus_.read(at_addr);
            int shift = ((ty & 2) << 1) | (tx & 2);
            uint8_t pal = (attr >> shift) & 3;

            uint16_t tile_base = bg_pt + tile * 16;
            for (int y = 0; y < 8; y++) {
                uint8_t lo = ppu_bus_.read(tile_base + y);
                uint8_t hi = ppu_bus_.read(tile_base + y + 8);
                for (int x = 0; x < 8; x++) {
                    int bit = 7 - x;
                    uint8_t c = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                    int px = tx * 8 + x, py = ty * 8 + y;
                    bg_opaque_[py * 256 + px] = (c != 0);  // 第 10 章の優先度用
                    uint8_t color_idx =
                        (c == 0) ? ppu_bus_.palette(0) : ppu_bus_.palette(pal * 4 + c);
                    fb_[py * 256 + px] = kNesPalette[color_idx & 0x3F];
                }
            }
        }
    }
}

void Ppu::render_sprites_simple() {}

}  // namespace nes
