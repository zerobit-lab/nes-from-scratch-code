// PPU 実装（背景 + スプライト + スクロール、走査線精度）。docs/08〜11 参照。
#include "nes/ppu.hpp"

#include <algorithm>

#include "nes/cpu.hpp"
#include "nes/serialize.hpp"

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
        if (v_ < 0x3F00) {
            v = data_buffer_;  // 遅延読み出し
            data_buffer_ = ppu_bus_.read(v_);
        } else {
            v = ppu_bus_.read(v_);  // パレットだけ即時
            data_buffer_ = ppu_bus_.read(v_ - 0x1000);  // 裏の NT をバッファへ
        }
        v_ += (ctrl_ & 0x04) ? 32 : 1;
        return v;
    }
    return 0;
}

void Ppu::write(uint16_t addr, uint8_t value) {
    uint16_t r = 0x2000 + (addr & 7);
    switch (r) {
    case 0x2000:  // PPUCTRL
        ctrl_ = value;
        t_ = (t_ & 0xF3FF) | ((value & 3) << 10);  // NN（ネームテーブル選択）も t へ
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
    case 0x2005:  // PPUSCROLL
        if (!w_) {
            t_ = (t_ & 0xFFE0) | (value >> 3);  // 上位 5bit → coarse X
            x_ = value & 7;                     // 下位 3bit → fine X
            w_ = true;
        } else {
            // 下位 3bit → fine Y（bit14-12）、上位 5bit → coarse Y（bit9-5）
            t_ = (t_ & 0x8C1F) | ((value & 7) << 12) | ((value & 0xF8) << 2);
            w_ = false;
        }
        break;
    case 0x2006:  // PPUADDR
        if (!w_) {
            t_ = (t_ & 0x00FF) | ((value & 0x3F) << 8);  // 上位バイト（bit14 は 0）
            w_ = true;
        } else {
            t_ = (t_ & 0xFF00) | value;  // 下位バイト
            v_ = t_;                     // 2 回目で初めて「現在地」が動く
            w_ = false;
        }
        break;
    case 0x2007:  // PPUDATA
        ppu_bus_.write(v_, value);
        v_ += (ctrl_ & 0x04) ? 32 : 1;
        break;
    }
}

bool Ppu::frame_ready() {
    if (frame_done_) {
        frame_done_ = false;
        return true;
    }
    return false;
}

// ---- loopy v レジスタの更新（NESdev: PPU scrolling 直訳）-------------------
void Ppu::inc_x() {
    if ((v_ & 0x001F) == 31) {
        v_ &= ~0x001F;
        v_ ^= 0x0400;
    } else {
        v_ += 1;
    }
}

void Ppu::inc_y() {
    if ((v_ & 0x7000) != 0x7000) {
        v_ += 0x1000;
    } else {
        v_ &= ~0x7000;
        int y = (v_ & 0x03E0) >> 5;
        if (y == 29) {
            y = 0;
            v_ ^= 0x0800;
        } else if (y == 31) {
            y = 0;
        } else {
            y++;
        }
        v_ = (v_ & ~0x03E0) | (y << 5);
    }
}

void Ppu::copy_x() {
    v_ = (v_ & ~0x041F) | (t_ & 0x041F);
}

void Ppu::copy_y() {
    v_ = (v_ & ~0x7BE0) | (t_ & 0x7BE0);
}

// ---- 背景シフトレジスタ -----------------------------------------------------
void Ppu::reload_shifters() {
    sr_pat_lo_ = (sr_pat_lo_ & 0xFF00) | bg_lo_;
    sr_pat_hi_ = (sr_pat_hi_ & 0xFF00) | bg_hi_;
    sr_at_lo_ = (sr_at_lo_ & 0xFF00) | ((at_byte_ & 1) ? 0xFF : 0x00);
    sr_at_hi_ = (sr_at_hi_ & 0xFF00) | ((at_byte_ & 2) ? 0xFF : 0x00);
}

void Ppu::shift_bg() {
    sr_pat_lo_ <<= 1;
    sr_pat_hi_ <<= 1;
    sr_at_lo_ <<= 1;
    sr_at_hi_ <<= 1;
}

// ---- スプライト評価（次走査線ぶんを secondary OAM へ集める）-----------------
// 次の走査線に出るスプライトを OAM の 64 エントリから最大 8 個選び、secondary OAM に集める。
// dot 257 で「1 走査線先読み」して呼ぶ。OAM は並び順が保証されないため 64 個を総当たりする。
void Ppu::evaluate_sprites() {
    // プリレンダ(261)の次は走査線 0、それ以外は今の走査線 +1。これが「次に描く行」。
    int target = (scanline_ == 261) ? 0 : scanline_ + 1;
    int h = (ctrl_ & 0x20) ? 16 : 8;  // スプライト高さ。PPUCTRL bit5=1 で 8x16、0 で 8x8
    sec_count_ = 0;                    // この走査線に出すスプライトの数（0〜8）
    for (int i = 0; i < 64; i++) {     // 全 64 エントリを順に調べる
        uint8_t y = oam_[i * 4 + 0];   // エントリ i の Y 座標（1 エントリ = 4 バイト）
        // スプライトは OAM の Y 値より 1 行下から表示される。diff が 0〜h-1 ならこの行にかかる。
        int diff = target - y - 1;
        if (diff >= 0 && diff < h) {
            if (sec_count_ < 8) {
                // この行にかかるので 4 バイトまるごと secondary OAM へコピー
                sec_oam_[sec_count_ * 4 + 0] = oam_[i * 4 + 0];
                sec_oam_[sec_count_ * 4 + 1] = oam_[i * 4 + 1];
                sec_oam_[sec_count_ * 4 + 2] = oam_[i * 4 + 2];
                sec_oam_[sec_count_ * 4 + 3] = oam_[i * 4 + 3];
                sec_is_zero_[sec_count_] = (i == 0);  // エントリ 0 か？ sprite 0 hit 判定で使う
                sec_count_++;
            } else {
                // 9 個目＝「1 走査線 8 個」の上限超過。overflow を立てて以降は捨てる。
                status_ |= 0x20;  // sprite overflow
                break;
            }
        }
    }
}

// ---- 1 ピクセルを合成して framebuffer に書く --------------------------------
void Ppu::render_pixel() {
    int x = dot_ - 1;  // 0..255

    // 背景ピクセル：PPUMASK bit3=背景表示 ON かつ「左端 8px クリッピング」に引っかからない時だけ求める。
    uint8_t bg_pix = 0, bg_pal = 0;  // pix=パターンの番号(0-3, 0は透明) / pal=パレット番号(0-3)
    if ((mask_ & 0x08) && !(!(mask_ & 0x02) && x < 8)) {
        uint16_t bit = 0x8000 >> x_;  // fine X(x_) でシフトレジスタの「今のピクセル」を選ぶ
        bg_pix = ((sr_pat_lo_ & bit) ? 1 : 0) | ((sr_pat_hi_ & bit) ? 2 : 0);  // 2 プレーンから 2bit を組み立てる
        bg_pal = ((sr_at_lo_ & bit) ? 1 : 0) | ((sr_at_hi_ & bit) ? 2 : 0);    // 属性でパレット(0〜3)を選択
    }

    // スプライトピクセル：secondary OAM を前から見て、最初に「不透明」だったものを採用する
    // （前方のエントリほど優先）。PPUMASK bit4=スプライト表示 ON かつ左端クリッピング外の時だけ。
    uint8_t spr_pix = 0, spr_pal = 0;
    bool spr_behind = false, spr_is_zero = false;  // behind=背景の裏に隠れる / is_zero=エントリ 0
    if ((mask_ & 0x10) && !(!(mask_ & 0x04) && x < 8)) {
        int h = (ctrl_ & 0x20) ? 16 : 8;
        for (int i = 0; i < sec_count_; i++) {
            uint8_t sy = sec_oam_[i * 4 + 0];    // Y 座標
            uint8_t tile = sec_oam_[i * 4 + 1];  // タイル番号
            uint8_t attr = sec_oam_[i * 4 + 2];  // 属性（パレット・優先度・反転）
            uint8_t sx = sec_oam_[i * 4 + 3];    // X 座標
            int dx = x - sx;            // このスプライト内での横位置(0-7)
            if (dx < 0 || dx >= 8) {
                continue;               // 今の x はこのスプライトの横幅の外 → 次へ
            }
            int row = scanline_ - sy - 1;  // スプライト内の縦位置。OAM Y+1 から表示
            if (row < 0 || row >= h) {
                continue;               // 縦方向に外れている → 次へ
            }
            bool flip_h = attr & 0x40;  // 属性 bit6: 左右反転
            bool flip_v = attr & 0x80;  // 属性 bit7: 上下反転
            int trow = flip_v ? (h - 1 - row) : row;  // 上下反転なら行を裏返す

            uint16_t tile_base;
            int ty;
            if (ctrl_ & 0x20) {  // 8x16
                uint8_t base_id = tile & 0xFE;
                uint16_t pt = (tile & 1) ? 0x1000 : 0x0000;
                if (trow < 8) {
                    tile_base = pt + base_id * 16;
                    ty = trow;
                } else {
                    tile_base = pt + (base_id + 1) * 16;
                    ty = trow - 8;
                }
            } else {  // 8x8
                uint16_t pt = (ctrl_ & 0x08) ? 0x1000 : 0x0000;
                tile_base = pt + tile * 16;
                ty = trow;
            }
            uint8_t lo = ppu_bus_.read(tile_base + ty);
            uint8_t hi = ppu_bus_.read(tile_base + ty + 8);
            int bit = flip_h ? dx : (7 - dx);
            uint8_t c = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
            if (c == 0) {
                continue;  // 透明
            }
            spr_pix = c;
            spr_pal = attr & 0x03;
            spr_behind = attr & 0x20;
            spr_is_zero = sec_is_zero_[i];
            break;  // 前にあるものを採用
        }
    }

    // 背景とスプライトの合成（2×2 分岐）。pix==0 は「透明」を意味する。
    uint8_t color_idx;
    if (bg_pix == 0 && spr_pix == 0) {
        color_idx = ppu_bus_.palette(0);                            // 両方透明 → 共通背景色
    } else if (bg_pix == 0) {
        color_idx = ppu_bus_.palette(0x10 + spr_pal * 4 + spr_pix);  // 背景だけ透明 → スプライト
    } else if (spr_pix == 0) {
        color_idx = ppu_bus_.palette(bg_pal * 4 + bg_pix);          // スプライトだけ透明 → 背景
    } else {
        // 両方不透明：ここでだけ sprite 0 hit を判定する。エントリ 0 かつ x!=255、
        // かつ背景・スプライト両方が表示 ON(mask bit3,4) の時に status の bit6 を立てる。
        if (spr_is_zero && x != 255 && (mask_ & 0x18) == 0x18) {
            status_ |= 0x40;
        }
        // 勝者は優先度ビット次第：behind なら背景が前、そうでなければスプライトが前。
        color_idx = spr_behind ? ppu_bus_.palette(bg_pal * 4 + bg_pix)
                               : ppu_bus_.palette(0x10 + spr_pal * 4 + spr_pix);
    }
    fb_[scanline_ * 256 + x] = apply_emphasis(kNesPalette[color_idx & 0x3F]);
}

// PPUMASK の強調ビット (bit5-7) を最終ピクセルに適用する。docs/11 参照。
uint32_t Ppu::apply_emphasis(uint32_t argb) const {
    if ((mask_ & 0xE0) == 0) {
        return argb;
    }
    uint8_t r = (argb >> 16) & 0xFF, g = (argb >> 8) & 0xFF, b = argb & 0xFF;
    auto scale = [](uint8_t c, float f) {
        return uint8_t(std::min(255.f, c * f));
    };
    if (mask_ & 0x20) {  // R 強調
        g = scale(g, 0.75f);
        b = scale(b, 0.75f);
    }
    if (mask_ & 0x40) {  // G 強調
        r = scale(r, 0.75f);
        b = scale(b, 0.75f);
    }
    if (mask_ & 0x80) {  // B 強調
        r = scale(r, 0.75f);
        g = scale(g, 0.75f);
    }
    return 0xFF000000 | (r << 16) | (g << 8) | b;
}

// PPU の 1 ドット分を進める心臓部。毎ドット呼ばれ、(scanline_, dot_) の位置に応じて
// 背景フェッチ・v レジスタ更新・スプライト評価・ピクセル出力・VBlank を使い分ける。
void Ppu::step() {
    bool visible = scanline_ >= 0 && scanline_ < 240;  // 画面に映る走査線(0-239)か
    bool prerender = scanline_ == 261;                 // 次フレーム準備の走査線か
    bool render_line = visible || prerender;           // フェッチと v 更新を行う走査線か

    // 描画 ON かつ描画対象の走査線のときだけ、背景タイルのフェッチと v レジスタの更新を行う
    if (rendering_enabled() && render_line) {
        // 背景フェッチ：可視部の dot 2-257 と、次ライン先読みの dot 321-337 で動く。
        // 8 ドットかけて 1 タイル分を NT→AT→下位→上位の順に読む（(dot_-1)&7 が周期内の位置）。
        if ((dot_ >= 2 && dot_ <= 257) || (dot_ >= 321 && dot_ <= 337)) {
            shift_bg();  // シフトレジスタを 1 ビット進める（毎ドット）
            switch ((dot_ - 1) & 7) {
            case 0:
                // 8 ドットの区切り。読み終えた 1 タイル分をシフトレジスタへ装填し、
                // 次タイルの絵の番号(ネームテーブル値)を v の下位 12bit のアドレスから読む。
                reload_shifters();
                nt_byte_ = ppu_bus_.read(0x2000 | (v_ & 0x0FFF));
                break;
            case 2: {
                // 属性バイトを読み、このタイルが使うパレット番号(0-3)を取り出す。
                // a=属性テーブルのアドレス、shift=32x32px 内の 4 ブロックのどれを使うか。
                uint16_t a = 0x23C0 | (v_ & 0x0C00) | ((v_ >> 4) & 0x38) |
                             ((v_ >> 2) & 0x07);
                uint8_t b = ppu_bus_.read(a);
                int shift = ((v_ >> 4) & 4) | (v_ & 2);
                at_byte_ = (b >> shift) & 3;
                break;
            }
            case 4:
                // パターンテーブルから下位ビットプレーンを読む。
                // nt_byte_*16=タイル先頭、(v_>>12)&7=fine Y(タイル内の行)。
                bg_lo_ = ppu_bus_.read(bg_pt_base() + nt_byte_ * 16 +
                                   ((v_ >> 12) & 7));
                break;
            case 6:
                // 上位ビットプレーン（下位の 8 バイト先）を読む。
                bg_hi_ = ppu_bus_.read(bg_pt_base() + nt_byte_ * 16 +
                                   ((v_ >> 12) & 7) + 8);
                break;
            case 7:
                inc_x();  // 1 タイル読み終えたので v の列(coarse X)を次へ進める
                break;
            }
        }
        if (dot_ == 256) {
            inc_y();  // 走査線の末尾で v の縦位置(fine Y/coarse Y)を 1 段下げる
        }
        if (dot_ == 257) {
            // 行頭の準備：装填し直し、横位置を t から復元（次の行も同じ左端から描く）
            reload_shifters();
            copy_x();
        }
        if (prerender && dot_ >= 280 && dot_ <= 304) {
            copy_y();  // フレーム頭のここでだけ、縦位置を t から復元（一番上の行へ戻す）
        }
        // dot 257 で「次の走査線」に出るスプライトを先読みして集める（11.5）
        if (dot_ == 257) {
            evaluate_sprites();
        }
        // 走査線ごとに 1 回、MMC3 の IRQ カウンタを進める（14.5）
        if (dot_ == 260) {
            ppu_bus_.on_a12_clock();
        }
    }

    // 可視範囲(走査線 0-239 / dot 1-256)では、この 1 ピクセルを合成して出力する（11.6）
    if (visible && dot_ >= 1 && dot_ <= 256) {
        render_pixel();
    }

    // VBlank 開始：scanline 241 の dot 1 でフラグを立て、許可されていれば NMI を撃つ。
    // ここで 1 フレーム完成とみなす（frame_done_）。
    if (scanline_ == 241 && dot_ == 1) {
        status_ |= 0x80;
        if ((ctrl_ & 0x80) && cpu_) {
            cpu_->trigger_nmi();
        }
        frame_done_ = true;
    }
    // プリレンダの先頭で、前フレームに立った VBlank / sprite 0 hit / overflow を掃除する
    if (scanline_ == 261 && dot_ == 1) {
        status_ &= ~0xE0;
    }

    advance_dot();  // (scanline_, dot_) を次の 1 ドットへ進める（8.10）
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

// ===== セーブステート（第 19 章）=====
// メンバを宣言順に機械的に流す。CHR/VRAM/パレットは PpuBus が持つので委譲する。
void Ppu::serialize(std::ostream& s) const {
    ppu_bus_.serialize(s);
    wr_pod(s, ctrl_);
    wr_pod(s, mask_);
    wr_pod(s, status_);
    wr_pod(s, oamaddr_);
    wr_pod(s, v_);
    wr_pod(s, t_);
    wr_pod(s, x_);
    wr_pod(s, w_);
    wr_pod(s, data_buffer_);
    wr_pod(s, scanline_);
    wr_pod(s, dot_);
    wr_pod(s, odd_frame_);
    wr_pod(s, oam_);
    wr_pod(s, nt_byte_);
    wr_pod(s, at_byte_);
    wr_pod(s, bg_lo_);
    wr_pod(s, bg_hi_);
    wr_pod(s, sr_pat_lo_);
    wr_pod(s, sr_pat_hi_);
    wr_pod(s, sr_at_lo_);
    wr_pod(s, sr_at_hi_);
    wr_pod(s, sec_oam_);
    wr_pod(s, sec_is_zero_);
    wr_pod(s, sec_count_);
    wr_pod(s, fb_);
    wr_pod(s, frame_done_);
}
void Ppu::deserialize(std::istream& s) {
    ppu_bus_.deserialize(s);
    rd_pod(s, ctrl_);
    rd_pod(s, mask_);
    rd_pod(s, status_);
    rd_pod(s, oamaddr_);
    rd_pod(s, v_);
    rd_pod(s, t_);
    rd_pod(s, x_);
    rd_pod(s, w_);
    rd_pod(s, data_buffer_);
    rd_pod(s, scanline_);
    rd_pod(s, dot_);
    rd_pod(s, odd_frame_);
    rd_pod(s, oam_);
    rd_pod(s, nt_byte_);
    rd_pod(s, at_byte_);
    rd_pod(s, bg_lo_);
    rd_pod(s, bg_hi_);
    rd_pod(s, sr_pat_lo_);
    rd_pod(s, sr_pat_hi_);
    rd_pod(s, sr_at_lo_);
    rd_pod(s, sr_at_hi_);
    rd_pod(s, sec_oam_);
    rd_pod(s, sec_is_zero_);
    rd_pod(s, sec_count_);
    rd_pod(s, fb_);
    rd_pod(s, frame_done_);
}

}  // namespace nes
