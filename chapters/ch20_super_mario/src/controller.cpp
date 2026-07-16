#include "nes/controller.hpp"

#include "nes/serialize.hpp"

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

void Controller::serialize(std::ostream& s) const {
    wr_pod(s, state_);
    wr_pod(s, shift_);
    wr_pod(s, strobe_);
}
void Controller::deserialize(std::istream& s) {
    rd_pod(s, state_);
    rd_pod(s, shift_);
    rd_pod(s, strobe_);
}

}  // namespace nes
