#pragma once
#include <cstdint>
#include <iosfwd>
#include <memory>
#include "nes/cartridge.hpp"

namespace nes {

class Mapper {
public:
    virtual ~Mapper() = default;

    virtual uint8_t cpu_read(uint16_t a) = 0;
    virtual void cpu_write(uint16_t a, uint8_t v) = 0;
    virtual uint8_t ppu_read(uint16_t a) = 0;
    virtual void ppu_write(uint16_t a, uint8_t v) = 0;
    virtual Mirroring mirroring() const = 0;

    // スキャンライン IRQ（MMC3 などで使う）
    virtual void on_a12_clock() {}
    virtual bool irq_pending() const { return false; }
    virtual void clear_irq() {}

    // セーブステート（第 19 章）。バンクレジスタ等の状態を持つマッパーが上書きする。
    // SRAM と CHR-RAM は System 側がまとめて流すのでここでは扱わない。
    virtual void serialize(std::ostream&) const {}
    virtual void deserialize(std::istream&) {}

    static std::unique_ptr<Mapper> create(Cartridge& c);
};

}  // namespace nes
