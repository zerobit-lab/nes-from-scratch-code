#pragma once
#include <cstdint>
#include <iosfwd>

namespace nes {

class Controller {
public:
    void set_state(uint8_t btns) { state_ = btns; }  // SDL から
    void write(uint8_t v);
    uint8_t read();

    void serialize(std::ostream& s) const;  // セーブステート（第 19 章）
    void deserialize(std::istream& s);

private:
    uint8_t state_ = 0;  // 現在押されているボタン
    uint8_t shift_ = 0;  // ラッチされたコピー
    bool strobe_ = false;
};

}  // namespace nes
