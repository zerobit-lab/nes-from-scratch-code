// CPU 実装。docs/04-05 参照。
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
    const OpEntry& e = kTable[op];
    Operand o = (this->*e.am)();
    cycles_ = e.base_cycles;
    if (e.extra_on_cross && o.page_crossed) {
        cycles_++;
    }
    (this->*e.fn)(o);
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
Cpu::Operand Cpu::am_imp() {
    return {0, false};
}

void Cpu::LDA(Operand o) {
    s_.a = rd(o.addr);
    set_zn(s_.a);
}
void Cpu::LDX(Operand o) {
    s_.x = rd(o.addr);
    set_zn(s_.x);
}
void Cpu::LDY(Operand o) {
    s_.y = rd(o.addr);
    set_zn(s_.y);
}
void Cpu::STA(Operand o) {
    wr(o.addr, s_.a);
}
void Cpu::STX(Operand o) {
    wr(o.addr, s_.x);
}
void Cpu::STY(Operand o) {
    wr(o.addr, s_.y);
}
void Cpu::TAX(Operand) {
    s_.x = s_.a;
    set_zn(s_.x);
}
void Cpu::TAY(Operand) {
    s_.y = s_.a;
    set_zn(s_.y);
}
void Cpu::TXA(Operand) {
    s_.a = s_.x;
    set_zn(s_.a);
}
void Cpu::TYA(Operand) {
    s_.a = s_.y;
    set_zn(s_.a);
}
void Cpu::TSX(Operand) {
    s_.x = s_.s;
    set_zn(s_.x);
}
void Cpu::TXS(Operand) {
    s_.s = s_.x;
}

void Cpu::ADC(Operand o) {
    uint8_t m = rd(o.addr);
    uint16_t s = s_.a + m + (get_flag(FC) ? 1 : 0);
    set_flag(FC, s > 0xFF);
    set_flag(FV, ((s_.a ^ s) & (m ^ s) & 0x80) != 0);
    s_.a = s & 0xFF;
    set_zn(s_.a);
}
void Cpu::SBC(Operand o) {
    uint8_t m = ~rd(o.addr);  // ADC との違いはここだけ（M をビット反転）
    uint16_t s = s_.a + m + (get_flag(FC) ? 1 : 0);
    set_flag(FC, s > 0xFF);
    set_flag(FV, ((s_.a ^ s) & (m ^ s) & 0x80) != 0);
    s_.a = s & 0xFF;
    set_zn(s_.a);
}

void Cpu::cmp_impl(uint8_t reg, Operand o) {
    uint8_t m = rd(o.addr);
    uint16_t r = reg - m;
    set_flag(FC, reg >= m);
    set_zn(static_cast<uint8_t>(r));
}
void Cpu::CMP(Operand o) {
    cmp_impl(s_.a, o);
}
void Cpu::CPX(Operand o) {
    cmp_impl(s_.x, o);
}
void Cpu::CPY(Operand o) {
    cmp_impl(s_.y, o);
}

void Cpu::AND(Operand o) {
    s_.a &= rd(o.addr);
    set_zn(s_.a);
}
void Cpu::ORA(Operand o) {
    s_.a |= rd(o.addr);
    set_zn(s_.a);
}
void Cpu::EOR(Operand o) {
    s_.a ^= rd(o.addr);
    set_zn(s_.a);
}

void Cpu::ASL_A(Operand) {
    set_flag(FC, s_.a & 0x80);
    s_.a <<= 1;
    set_zn(s_.a);
}
void Cpu::ASL(Operand o) {
    uint8_t v = rd(o.addr);
    set_flag(FC, v & 0x80);
    v <<= 1;
    wr(o.addr, v);
    set_zn(v);
}
void Cpu::LSR_A(Operand) {
    set_flag(FC, s_.a & 1);
    s_.a >>= 1;
    set_zn(s_.a);
}
void Cpu::LSR(Operand o) {
    uint8_t v = rd(o.addr);
    set_flag(FC, v & 1);
    v >>= 1;
    wr(o.addr, v);
    set_zn(v);
}
void Cpu::ROL_A(Operand) {
    bool c = get_flag(FC);
    set_flag(FC, s_.a & 0x80);
    s_.a = (s_.a << 1) | (c ? 1 : 0);
    set_zn(s_.a);
}
void Cpu::ROL(Operand o) {
    uint8_t v = rd(o.addr);
    bool c = get_flag(FC);
    set_flag(FC, v & 0x80);
    v = (v << 1) | (c ? 1 : 0);
    wr(o.addr, v);
    set_zn(v);
}
void Cpu::ROR_A(Operand) {
    bool c = get_flag(FC);
    set_flag(FC, s_.a & 1);
    s_.a = (s_.a >> 1) | (c ? 0x80 : 0);
    set_zn(s_.a);
}
void Cpu::ROR(Operand o) {
    uint8_t v = rd(o.addr);
    bool c = get_flag(FC);
    set_flag(FC, v & 1);
    v = (v >> 1) | (c ? 0x80 : 0);
    wr(o.addr, v);
    set_zn(v);
}

void Cpu::INC(Operand o) {
    uint8_t v = rd(o.addr) + 1;
    wr(o.addr, v);
    set_zn(v);
}
void Cpu::DEC(Operand o) {
    uint8_t v = rd(o.addr) - 1;
    wr(o.addr, v);
    set_zn(v);
}
void Cpu::INX(Operand) {
    s_.x++;
    set_zn(s_.x);
}
void Cpu::INY(Operand) {
    s_.y++;
    set_zn(s_.y);
}
void Cpu::DEX(Operand) {
    s_.x--;
    set_zn(s_.x);
}
void Cpu::DEY(Operand) {
    s_.y--;
    set_zn(s_.y);
}

void Cpu::branch_if(bool cond) {
    int8_t off = static_cast<int8_t>(rd(s_.pc++));
    if (cond) {
        uint16_t old = s_.pc;
        s_.pc = uint16_t(old + off);
        cycles_++;  // 分岐成立で +1
        if (page_crossed(old, s_.pc)) {
            cycles_++;  // ページ跨ぎでもう +1
        }
    }
}
void Cpu::BCC(Operand) {
    branch_if(!get_flag(FC));
}
void Cpu::BCS(Operand) {
    branch_if(get_flag(FC));
}
void Cpu::BNE(Operand) {
    branch_if(!get_flag(FZ));
}
void Cpu::BEQ(Operand) {
    branch_if(get_flag(FZ));
}
void Cpu::BPL(Operand) {
    branch_if(!get_flag(FN));
}
void Cpu::BMI(Operand) {
    branch_if(get_flag(FN));
}
void Cpu::BVC(Operand) {
    branch_if(!get_flag(FV));
}
void Cpu::BVS(Operand) {
    branch_if(get_flag(FV));
}

void Cpu::JMP(Operand o) {
    s_.pc = o.addr;
}
void Cpu::JSR(Operand o) {
    push16(s_.pc - 1);  // 6502 流：戻り先 - 1 を push
    s_.pc = o.addr;
}
void Cpu::RTS(Operand) {
    s_.pc = pop16() + 1;
}
void Cpu::RTI(Operand) {
    s_.p = (pop() & ~FB) | FU;
    s_.pc = pop16();
}

void Cpu::PHA(Operand) {
    push(s_.a);
}
void Cpu::PLA(Operand) {
    s_.a = pop();
    set_zn(s_.a);
}
void Cpu::PHP(Operand) {
    push(s_.p | FB | FU);  // push 時は B/U を立てる
}
void Cpu::PLP(Operand) {
    s_.p = (pop() & ~FB) | FU;  // B は無視、U は常に 1
}

void Cpu::CLC(Operand) {
    set_flag(FC, false);
}
void Cpu::SEC(Operand) {
    set_flag(FC, true);
}
void Cpu::CLI(Operand) {
    set_flag(FI, false);
}
void Cpu::SEI(Operand) {
    set_flag(FI, true);
}
void Cpu::CLV(Operand) {
    set_flag(FV, false);
}
void Cpu::CLD(Operand) {
    set_flag(FD, false);
}
void Cpu::SED(Operand) {
    set_flag(FD, true);
}

void Cpu::BIT(Operand o) {
    uint8_t m = rd(o.addr);
    set_flag(FZ, (s_.a & m) == 0);
    set_flag(FV, m & 0x40);
    set_flag(FN, m & 0x80);
}
void Cpu::BRK(Operand) {
    s_.pc++;  // BRK の後の 1 バイトはパディング
    push16(s_.pc);
    push(s_.p | FB | FU);
    set_flag(FI, true);
    s_.pc = rd16(0xFFFE);
}
void Cpu::NOP(Operand) {
    // ページ跨ぎサイクルは step() 側で加算される
}

// LAX = LDA + LDX（同時に A と X に読む）
void Cpu::LAX(Operand o) {
    s_.a = s_.x = rd(o.addr);
    set_zn(s_.a);
}
// SAX = store (A & X)
void Cpu::SAX(Operand o) {
    wr(o.addr, s_.a & s_.x);
}
// DCP = DEC + CMP
void Cpu::DCP(Operand o) {
    uint8_t v = rd(o.addr) - 1;
    wr(o.addr, v);
    uint16_t r = s_.a - v;
    set_flag(FC, s_.a >= v);
    set_zn(static_cast<uint8_t>(r));
}
// ISB = INC + SBC
void Cpu::ISB(Operand o) {
    uint8_t v = rd(o.addr) + 1;
    wr(o.addr, v);
    uint8_t m = ~v;
    uint16_t s = s_.a + m + (get_flag(FC) ? 1 : 0);
    set_flag(FC, s > 0xFF);
    set_flag(FV, ((s_.a ^ s) & (m ^ s) & 0x80) != 0);
    s_.a = s & 0xFF;
    set_zn(s_.a);
}
// SLO = ASL + ORA
void Cpu::SLO(Operand o) {
    uint8_t v = rd(o.addr);
    set_flag(FC, v & 0x80);
    v <<= 1;
    wr(o.addr, v);
    s_.a |= v;
    set_zn(s_.a);
}
// RLA = ROL + AND
void Cpu::RLA(Operand o) {
    uint8_t v = rd(o.addr);
    bool c = get_flag(FC);
    set_flag(FC, v & 0x80);
    v = (v << 1) | (c ? 1 : 0);
    wr(o.addr, v);
    s_.a &= v;
    set_zn(s_.a);
}
// SRE = LSR + EOR
void Cpu::SRE(Operand o) {
    uint8_t v = rd(o.addr);
    set_flag(FC, v & 1);
    v >>= 1;
    wr(o.addr, v);
    s_.a ^= v;
    set_zn(s_.a);
}
// RRA = ROR + ADC
void Cpu::RRA(Operand o) {
    uint8_t v = rd(o.addr);
    bool c = get_flag(FC);
    set_flag(FC, v & 1);
    v = (v >> 1) | (c ? 0x80 : 0);
    wr(o.addr, v);
    uint8_t m = v;
    uint16_t s = s_.a + m + (get_flag(FC) ? 1 : 0);
    set_flag(FC, s > 0xFF);
    set_flag(FV, ((s_.a ^ s) & (m ^ s) & 0x80) != 0);
    s_.a = s & 0xFF;
    set_zn(s_.a);
}

// 未定義 opcode（何もしない）
void Cpu::XXX(Operand) { /* TODO: 残りの非公式 */
}

// ===== nestest.log 互換トレース（docs/06 参照） =====

// ===== nestest.log 互換トレース（docs/06 参照） =====

}  // namespace nes
