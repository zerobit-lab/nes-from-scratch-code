#include "nes/controller.hpp"

namespace nes {

void Controller::write(uint8_t v) {
    bool s = v & 1;
    if (strobe_ && !s) {
        shift_ = state_;  // strobe 立下りで現在のボタン状態をラッチ
    }
    strobe_ = s;
}

uint8_t Controller::read() {
    if (strobe_) {
        return 0x40 | (state_ & 1);  // strobe 中は常に A を返す
    }
    uint8_t b = 0x40 | (shift_ & 1);  // 上位ビットは open bus 的な値
    shift_ = (shift_ >> 1) | 0x80;    // 1 ビット送り出す（8 回後は常に 1）
    return b;
}

}  // namespace nes
