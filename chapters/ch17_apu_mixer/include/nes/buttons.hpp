// NES コントローラのボタンビット割当。docs/12 参照。
// フロントエンド（main.cpp）が Controller クラスに触れずにボタン値を
// 組み立てられるよう、ビット定数だけを独立ヘッダに分離してある。
#pragma once
#include <cstdint>

namespace nes {

enum Button : uint8_t {
    BTN_A = 1 << 0,
    BTN_B = 1 << 1,
    BTN_SELECT = 1 << 2,
    BTN_START = 1 << 3,
    BTN_UP = 1 << 4,
    BTN_DOWN = 1 << 5,
    BTN_LEFT = 1 << 6,
    BTN_RIGHT = 1 << 7,
};

}  // namespace nes
