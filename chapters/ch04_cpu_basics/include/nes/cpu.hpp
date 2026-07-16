#pragma once
#include <cstdint>

namespace nes {

class Bus;

struct CpuState {
    uint16_t pc = 0;
    uint8_t a = 0;
    uint8_t x = 0;
    uint8_t y = 0;
    uint8_t s = 0xFD;
    uint8_t p = 0x24;
};

class Cpu {
public:
    explicit Cpu(Bus& bus) : bus_(bus) {}

    void reset();
    int step();

    const CpuState& state() const { return s_; }

private:
    enum Flag : uint8_t {
        FC = 1 << 0,
        FZ = 1 << 1,
        FI = 1 << 2,
        FD = 1 << 3,
        FB = 1 << 4,
        FU = 1 << 5,
        FV = 1 << 6,
        FN = 1 << 7,
    };

    struct Operand {
        uint16_t addr;
        bool page_crossed;
    };

    uint8_t rd(uint16_t a);
    void wr(uint16_t a, uint8_t v);
    uint16_t rd16(uint16_t a);
    uint16_t rd16_bug(uint16_t a);
    void push(uint8_t v);
    void push16(uint16_t v);
    uint8_t pop();
    uint16_t pop16();

    void set_flag(Flag f, bool v) { s_.p = v ? (s_.p | f) : (s_.p & ~f); }
    bool get_flag(Flag f) const { return s_.p & f; }
    void set_zn(uint8_t v) {
        set_flag(FZ, v == 0);
        set_flag(FN, v & 0x80);
    }
    bool page_crossed(uint16_t a, uint16_t b) const { return (a & 0xFF00) != (b & 0xFF00); }

    Operand am_imm();
    Operand am_zp();
    Operand am_zpx();
    Operand am_zpy();
    Operand am_abs();
    Operand am_abx();
    Operand am_aby();
    Operand am_ind();
    Operand am_izx();
    Operand am_izy();
    Operand am_rel();

    Bus& bus_;
    CpuState s_;
    int cycles_ = 0;
};

}  // namespace nes
