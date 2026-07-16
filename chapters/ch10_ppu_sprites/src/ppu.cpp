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
            render_sprites_simple();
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

// ===== 第 10 章：背景 + スプライトのフレーム末まとめ描画 ==================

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

void Ppu::render_sprites_simple() {
    bool size16 = ctrl_ & 0x20;  // bit5：0=8x8 / 1=8x16
    int height = size16 ? 16 : 8;
    uint16_t spr_pt = (ctrl_ & 0x08) ? 0x1000 : 0x0000;  // bit3：8x8 のPT

    // OAM の後ろから描く（最初のスプライトが最前面）
    for (int i = 63; i >= 0; i--) {
        uint8_t y = oam_[i * 4 + 0];
        uint8_t tile = oam_[i * 4 + 1];
        uint8_t attr = oam_[i * 4 + 2];
        uint8_t x = oam_[i * 4 + 3];
        if (y >= 0xEF) {
            continue;  // 画面外（Y≧239 は表示しない）
        }
        bool flip_h = attr & 0x40;   // 水平フリップ
        bool flip_v = attr & 0x80;   // 垂直フリップ
        bool behind = attr & 0x20;   // 優先度（背景より後ろ）
        uint8_t pal = attr & 0x03;   // パレット（4〜7 のうち）

        for (int row = 0; row < height; row++) {
            int sy = y + 1 + row;
            if (sy >= 240) {
                break;  // 画面下端を超えた
            }
            int trow = flip_v ? (height - 1 - row) : row;

            uint16_t tile_base;
            int tile_y;
            if (size16) {
                uint8_t base_id = tile & 0xFE;
                uint16_t pt = (tile & 1) ? 0x1000 : 0x0000;
                if (trow < 8) {
                    tile_base = pt + base_id * 16;  // 上半分
                    tile_y = trow;
                } else {
                    tile_base = pt + (base_id + 1) * 16;  // 下半分
                    tile_y = trow - 8;
                }
            } else {
                tile_base = spr_pt + tile * 16;
                tile_y = trow;
            }
            uint8_t lo = ppu_bus_.read(tile_base + tile_y);
            uint8_t hi = ppu_bus_.read(tile_base + tile_y + 8);

            for (int col = 0; col < 8; col++) {
                int sx = x + col;
                if (sx >= 256) {
                    break;
                }
                int bit = flip_h ? col : (7 - col);
                uint8_t c = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                if (c == 0) {
                    continue;  // 透明
                }
                // sprite 0 hit（簡易版：タイミングは粗い）
                if (i == 0 && bg_opaque_[sy * 256 + sx] && sx < 255) {
                    status_ |= 0x40;
                }
                // 優先度：背景が不透明なら behind スプライトはスキップ
                if (behind && bg_opaque_[sy * 256 + sx]) {
                    continue;
                }
                uint8_t color_idx = ppu_bus_.palette(0x10 + pal * 4 + c);
                fb_[sy * 256 + sx] = kNesPalette[color_idx & 0x3F];
            }
        }
    }
}

}  // namespace nes
