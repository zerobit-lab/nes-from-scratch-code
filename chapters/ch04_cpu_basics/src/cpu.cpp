// CPU 実装（骨組み）。docs/04 参照。
#include "nes/cpu.hpp"

#include "nes/bus.hpp"

namespace nes {

// ===== バス操作 =====
uint8_t Cpu::rd(uint16_t a) {
    return bus_.read(a);
}
void Cpu::wr(uint16_t a, uint8_t v) {
    bus_.write(a, v);
}
uint16_t Cpu::rd16(uint16_t a) {
    return rd(a) | (rd(a + 1) << 8);
}
// 上位バイトの読み出しでページを跨がない（6502 のバグ再現、am_ind で使用）
uint16_t Cpu::rd16_bug(uint16_t a) {
    uint16_t a2 = (a & 0xFF00) | static_cast<uint8_t>(a + 1);
    return rd(a) | (rd(a2) << 8);
}
// ===== スタック操作 =====
// スタックは $0100〜$01FF の 256 バイト。S は下位 8 bit のオフセット。
void Cpu::push(uint8_t v) {
    wr(0x0100 | s_.s, v);
    s_.s--;
}
uint8_t Cpu::pop() {
    s_.s++;
    return rd(0x0100 | s_.s);
}
void Cpu::push16(uint16_t v) {
    push(v >> 8);    // 上位バイトを先に push（アドレスが大きい方）
    push(v & 0xFF);  // 下位バイトが後（スタックは下に伸びる）
}
uint16_t Cpu::pop16() {
    uint16_t lo = pop();
    uint16_t hi = pop();
    return lo | (hi << 8);
}

// ===== RESET =====
// 電源 ON / RESET 信号で CPU は次の手順を踏む：
//   1. S を 3 引く（実機ではスタックを 3 回擬似 push する）
//   2. I フラグを立てる
//   3. PC を $FFFC-$FFFD から読み込む
//   4. 7 サイクル消費
void Cpu::reset() {
    s_.a = s_.x = s_.y = 0;
    s_.s = 0xFD;           // 0x00 から 3 引いた状態と等価
    s_.p = 0x24;           // I=1, unused=1
    s_.pc = rd16(0xFFFC);  // リセットベクタ
    cycles_ = 0;
}

int Cpu::step() {
    cycles_ = 0;
    uint8_t op = rd(s_.pc++);

    // TODO: op に基づいて命令を実行（第 5 章で実装）
    (void)op;

    return cycles_;
}

Cpu::Operand Cpu::am_imm() {
    Operand o;
    o.addr = s_.pc++;
    return o;
}
Cpu::Operand Cpu::am_zp() {
    Operand o;
    o.addr = rd(s_.pc++);
    return o;
}
Cpu::Operand Cpu::am_zpx() {
    Operand o;
    o.addr = (rd(s_.pc++) + s_.x) & 0xFF;
    return o;
}
Cpu::Operand Cpu::am_zpy() {
    Operand o;
    o.addr = (rd(s_.pc++) + s_.y) & 0xFF;
    return o;
}
Cpu::Operand Cpu::am_abs() {
    Operand o;
    o.addr = rd16(s_.pc);
    s_.pc += 2;
    return o;
}
Cpu::Operand Cpu::am_abx() {
    uint16_t base = rd16(s_.pc);
    s_.pc += 2;
    Operand o;
    o.addr = base + s_.x;
    o.page_crossed = page_crossed(base, o.addr);
    return o;
}
Cpu::Operand Cpu::am_aby() {
    uint16_t base = rd16(s_.pc);
    s_.pc += 2;
    Operand o;
    o.addr = base + s_.y;
    o.page_crossed = page_crossed(base, o.addr);
    return o;
}
Cpu::Operand Cpu::am_ind() {
    uint16_t ptr = rd16(s_.pc);
    s_.pc += 2;
    Operand o;
    o.addr = rd16_bug(ptr);
    return o;
}
Cpu::Operand Cpu::am_izx() {
    uint8_t z = rd(s_.pc++) + s_.x;
    Operand o;
    o.addr = rd(z & 0xFF) | (rd((z + 1) & 0xFF) << 8);
    return o;
}
Cpu::Operand Cpu::am_izy() {
    uint8_t z = rd(s_.pc++);
    uint16_t base = rd(z) | (rd((z + 1) & 0xFF) << 8);
    Operand o;
    o.addr = base + s_.y;
    o.page_crossed = page_crossed(base, o.addr);
    return o;
}
Cpu::Operand Cpu::am_rel() {
    int8_t off = static_cast<int8_t>(rd(s_.pc++));
    Operand o;
    o.addr = s_.pc + off;
    return o;
}

}  // namespace nes
