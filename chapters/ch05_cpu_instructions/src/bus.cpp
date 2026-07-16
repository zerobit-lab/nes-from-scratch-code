#include "nes/bus.hpp"
#include "nes/mapper.hpp"

namespace nes {

uint8_t Bus::read(uint16_t a) {
    if (a < 0x2000) {
        return ram_[a & 0x07FF];
    }
    if (a >= 0x4020) {
        return mapper_.cpu_read(a);
    }
    return 0;  // PPU/APU 領域は後の章で
}

void Bus::write(uint16_t a, uint8_t v) {
    if (a < 0x2000) {
        ram_[a & 0x07FF] = v;
        return;
    }
    if (a >= 0x4020) {
        mapper_.cpu_write(a, v);
    }
}

}  // namespace nes
