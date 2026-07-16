#pragma once
#include <cstdint>
#include <memory>
#include "nes/cartridge.hpp"

namespace nes {

class Mapper {
public:
    virtual ~Mapper() = default;

    // CPU バス側（$4020 以降の領域）
    virtual uint8_t cpu_read(uint16_t a) = 0;
    virtual void cpu_write(uint16_t a, uint8_t v) = 0;

    // PPU バス側（パターンテーブル等）— 第 8 章以降で使う
    virtual uint8_t ppu_read(uint16_t a) = 0;
    virtual void ppu_write(uint16_t a, uint8_t v) = 0;

    virtual Mirroring mirroring() const = 0;

    // ヘッダの mapper_id を見て適切な派生クラスを生成（第 13 章で実装）
    static std::unique_ptr<Mapper> create(Cartridge& c);
};

}  // namespace nes
