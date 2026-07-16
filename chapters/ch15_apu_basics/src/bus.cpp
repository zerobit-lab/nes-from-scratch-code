#include "nes/bus.hpp"

#include "nes/apu.hpp"
#include "nes/controller.hpp"
#include "nes/cpu.hpp"
#include "nes/mapper.hpp"
#include "nes/ppu.hpp"

namespace nes {

uint8_t Bus::read(uint16_t a) {
    if (a < 0x2000) {
        return ram_[a & 0x07FF];
    }
    if (a < 0x4000) {
        return ppu_->read(a);
    }
    if (a == 0x4015 && apu_) {
        return apu_->read_status();
    }
    if (a == 0x4016) {
        return pad1_ ? pad1_->read() : 0;
    }
    if (a == 0x4017) {
        return pad2_ ? pad2_->read() : 0;
    }
    if (a >= 0x4020) {
        return mapper_.cpu_read(a);
    }
    return 0;  // APU レジスタの未実装部分
}

void Bus::write(uint16_t a, uint8_t v) {
    if (a < 0x2000) {
        ram_[a & 0x07FF] = v;
        return;
    }
    if (a < 0x4000) {
        ppu_->write(a, v);
        return;
    }
    if (a >= 0x4000 && a <= 0x4013 && apu_) {
        apu_->write(a, v);
        return;
    }
    if (a == 0x4014) {  // OAM DMA
        uint16_t base = uint16_t(v) << 8;
        for (int i = 0; i < 256; i++) {
            ppu_->dma_write(uint8_t(i + ppu_->oam_addr()), read(base + i));
        }
        cpu_->add_stall(513);  // CPU を 513-514 サイクル止める
        return;
    }
    if (a == 0x4015 && apu_) {
        apu_->write_status(v);
        return;
    }
    if (a == 0x4016) {
        if (pad1_) {
            pad1_->write(v);
        }
        if (pad2_) {
            pad2_->write(v);
        }
        return;
    }
    if (a == 0x4017) {
        if (apu_) {
            apu_->write_frame_counter(v);
        }
        return;
    }
    if (a >= 0x4020) {
        mapper_.cpu_write(a, v);
        return;
    }
}

}  // namespace nes
