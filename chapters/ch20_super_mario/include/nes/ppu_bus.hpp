#pragma once
#include <array>
#include <cstdint>
#include <iosfwd>

namespace nes {

class Mapper;

// PPU 側のアドレス空間（$0000-$3FFF）をまとめた「2 本目のバス」。
// パターンテーブル（CHR, Mapper へ委譲）／ネームテーブル（VRAM 2KB）／
// パレット RAM を保持する。CPU 側のシステムバス（class Bus）とは別物で、
// PPU が自分のメモリを読み書きするための専用バス。
class PpuBus {
public:
    explicit PpuBus(Mapper& mapper) : mapper_(mapper) {}

    uint8_t read(uint16_t a);
    void write(uint16_t a, uint8_t v);
    void on_a12_clock();  // MMC3 の IRQ カウンタを 1 つ進める

    // 描画のカラーマルチプレクサ用：パレット RAM（0-31）を直接引く。
    uint8_t palette(uint8_t i) const { return palette_[i & 0x1F]; }

    void serialize(std::ostream& s) const;  // セーブステート（第 19 章）
    void deserialize(std::istream& s);

private:
    uint16_t mirror_nt(uint16_t a);

    Mapper& mapper_;
    std::array<uint8_t, 2048> vram_{};  // ネームテーブル 2KB
    std::array<uint8_t, 32> palette_{};
};

}  // namespace nes
