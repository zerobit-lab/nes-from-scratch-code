#pragma once
#include <cstdint>

namespace nes {

class Controller {
public:
    void set_state(uint8_t btns) { state_ = btns; }  // SDL から
    void write(uint8_t v);
    uint8_t read();

private:
    uint8_t state_ = 0;  // 現在押されているボタン
    uint8_t shift_ = 0;  // ラッチされたコピー
    bool strobe_ = false;
};

}  // namespace nes
