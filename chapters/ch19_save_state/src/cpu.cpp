// CPU 実装。docs/04-07 参照。
#include "nes/cpu.hpp"

#include "nes/bus.hpp"
#include "nes/serialize.hpp"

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
    stall_ = 0;
    total_cycles_ = 7;
    nmi_pending_ = irq_pending_ = false;
}

void Cpu::service_interrupt(uint16_t vec) {
    push16(s_.pc);
    push((s_.p & ~FB) | FU);
    set_flag(FI, true);
    s_.pc = rd16(vec);
    cycles_ += 7;
}

int Cpu::step() {
    if (stall_ > 0) {
        int n = stall_;
        stall_ = 0;
        total_cycles_ += n;
        return n;
    }
    cycles_ = 0;
    if (nmi_pending_) {
        nmi_pending_ = false;
        service_interrupt(0xFFFA);
        total_cycles_ += cycles_;
        return cycles_;
    }
    if (irq_pending_ && !get_flag(FI)) {
        irq_pending_ = false;
        service_interrupt(0xFFFE);
        total_cycles_ += cycles_;
        return cycles_;
    }
    irq_pending_ = false;

    if (tracing_) {
        build_trace();  // 命令実行前の状態を保存
    }

    uint8_t op = rd(s_.pc++);
    const OpEntry& e = kTable[op];
    Operand o = (this->*e.am)();
    cycles_ = e.base_cycles;
    if (e.extra_on_cross && o.page_crossed) {
        cycles_++;
    }
    (this->*e.fn)(o);
    total_cycles_ += cycles_;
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
    push(s_.p | FB | FU);
}
void Cpu::PLP(Operand) {
    s_.p = (pop() & ~FB) | FU;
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

// ===== nestest.log 互換トレース（docs/06 参照） =====

void Cpu::step_with_trace_to(FILE* f) {
    step();
    if (tracing_) {
        print_trace(f, last_trace_);
    }
}

int Cpu::am_bytes(Operand (Cpu::*am)()) {
    if (am == &Cpu::am_imp) {
        return 1;
    }
    if (am == &Cpu::am_imm) {
        return 2;
    }
    if (am == &Cpu::am_zp) {
        return 2;
    }
    if (am == &Cpu::am_zpx) {
        return 2;
    }
    if (am == &Cpu::am_zpy) {
        return 2;
    }
    if (am == &Cpu::am_rel) {
        return 2;
    }
    if (am == &Cpu::am_abs) {
        return 3;
    }
    if (am == &Cpu::am_abx) {
        return 3;
    }
    if (am == &Cpu::am_aby) {
        return 3;
    }
    if (am == &Cpu::am_ind) {
        return 3;
    }
    if (am == &Cpu::am_izx) {
        return 2;
    }
    if (am == &Cpu::am_izy) {
        return 2;
    }
    return 1;
}

const char* Cpu::mnemonic(void (Cpu::*fn)(Operand)) {
    if (fn == &Cpu::LDA) {
        return "LDA";
    }
    if (fn == &Cpu::LDX) {
        return "LDX";
    }
    if (fn == &Cpu::LDY) {
        return "LDY";
    }
    if (fn == &Cpu::STA) {
        return "STA";
    }
    if (fn == &Cpu::STX) {
        return "STX";
    }
    if (fn == &Cpu::STY) {
        return "STY";
    }
    if (fn == &Cpu::TAX) {
        return "TAX";
    }
    if (fn == &Cpu::TAY) {
        return "TAY";
    }
    if (fn == &Cpu::TXA) {
        return "TXA";
    }
    if (fn == &Cpu::TYA) {
        return "TYA";
    }
    if (fn == &Cpu::TSX) {
        return "TSX";
    }
    if (fn == &Cpu::TXS) {
        return "TXS";
    }
    if (fn == &Cpu::ADC) {
        return "ADC";
    }
    if (fn == &Cpu::SBC) {
        return "SBC";
    }
    if (fn == &Cpu::AND) {
        return "AND";
    }
    if (fn == &Cpu::ORA) {
        return "ORA";
    }
    if (fn == &Cpu::EOR) {
        return "EOR";
    }
    if (fn == &Cpu::CMP) {
        return "CMP";
    }
    if (fn == &Cpu::CPX) {
        return "CPX";
    }
    if (fn == &Cpu::CPY) {
        return "CPY";
    }
    if (fn == &Cpu::ASL) {
        return "ASL";
    }
    if (fn == &Cpu::LSR) {
        return "LSR";
    }
    if (fn == &Cpu::ROL) {
        return "ROL";
    }
    if (fn == &Cpu::ROR) {
        return "ROR";
    }
    if (fn == &Cpu::ASL_A) {
        return "ASL";
    }
    if (fn == &Cpu::LSR_A) {
        return "LSR";
    }
    if (fn == &Cpu::ROL_A) {
        return "ROL";
    }
    if (fn == &Cpu::ROR_A) {
        return "ROR";
    }
    if (fn == &Cpu::INC) {
        return "INC";
    }
    if (fn == &Cpu::DEC) {
        return "DEC";
    }
    if (fn == &Cpu::INX) {
        return "INX";
    }
    if (fn == &Cpu::INY) {
        return "INY";
    }
    if (fn == &Cpu::DEX) {
        return "DEX";
    }
    if (fn == &Cpu::DEY) {
        return "DEY";
    }
    if (fn == &Cpu::BCC) {
        return "BCC";
    }
    if (fn == &Cpu::BCS) {
        return "BCS";
    }
    if (fn == &Cpu::BNE) {
        return "BNE";
    }
    if (fn == &Cpu::BEQ) {
        return "BEQ";
    }
    if (fn == &Cpu::BPL) {
        return "BPL";
    }
    if (fn == &Cpu::BMI) {
        return "BMI";
    }
    if (fn == &Cpu::BVC) {
        return "BVC";
    }
    if (fn == &Cpu::BVS) {
        return "BVS";
    }
    if (fn == &Cpu::JMP) {
        return "JMP";
    }
    if (fn == &Cpu::JSR) {
        return "JSR";
    }
    if (fn == &Cpu::RTS) {
        return "RTS";
    }
    if (fn == &Cpu::RTI) {
        return "RTI";
    }
    if (fn == &Cpu::PHA) {
        return "PHA";
    }
    if (fn == &Cpu::PLA) {
        return "PLA";
    }
    if (fn == &Cpu::PHP) {
        return "PHP";
    }
    if (fn == &Cpu::PLP) {
        return "PLP";
    }
    if (fn == &Cpu::CLC) {
        return "CLC";
    }
    if (fn == &Cpu::SEC) {
        return "SEC";
    }
    if (fn == &Cpu::CLI) {
        return "CLI";
    }
    if (fn == &Cpu::SEI) {
        return "SEI";
    }
    if (fn == &Cpu::CLV) {
        return "CLV";
    }
    if (fn == &Cpu::CLD) {
        return "CLD";
    }
    if (fn == &Cpu::SED) {
        return "SED";
    }
    if (fn == &Cpu::BIT) {
        return "BIT";
    }
    if (fn == &Cpu::BRK) {
        return "BRK";
    }
    if (fn == &Cpu::NOP) {
        return "NOP";
    }
    if (fn == &Cpu::LAX) {
        return "*LAX";
    }
    if (fn == &Cpu::SAX) {
        return "*SAX";
    }
    if (fn == &Cpu::DCP) {
        return "*DCP";
    }
    if (fn == &Cpu::ISB) {
        return "*ISB";
    }
    if (fn == &Cpu::SLO) {
        return "*SLO";
    }
    if (fn == &Cpu::RLA) {
        return "*RLA";
    }
    if (fn == &Cpu::SRE) {
        return "*SRE";
    }
    if (fn == &Cpu::RRA) {
        return "*RRA";
    }
    if (fn == &Cpu::XXX) {
        return "*NOP";
    }
    return "???";
}

// nestest.log 互換のプレフィックス判定。
// テーブルに `*LAX` など `*` 付きで登録した命令、
// および非公式 NOP / SBC ($EB) スロットを「非公式」扱いにする。

static bool is_unofficial_opcode(uint8_t op) {
    static const uint8_t kUnoff[] = {
        // *NOP
        0x04, 0x0C, 0x14, 0x1A, 0x1C, 0x34, 0x3A, 0x3C, 0x44, 0x54, 0x5A,
        0x5C, 0x64, 0x74, 0x7A, 0x7C, 0x80, 0xD4, 0xDA, 0xDC, 0xF4, 0xFA, 0xFC,
        // *SBC
        0xEB,
    };
    for (uint8_t u : kUnoff) {
        if (u == op) {
            return true;
        }
    }
    return false;
}

void Cpu::build_trace() {
    TraceLine& t = last_trace_;
    t.pc = s_.pc;
    t.before = s_;
    t.total_cycles = total_cycles_;

    uint8_t op = bus_.read(s_.pc);
    const OpEntry& e = kTable[op];
    // 分岐命令はテーブル上 imp 登録（オフセットは branch_if 内で読む）だが、
    // 実際は 2 バイト命令なのでトレース用に補正する
    bool is_branch = e.fn == &Cpu::BCC || e.fn == &Cpu::BCS || e.fn == &Cpu::BNE || e.fn == &Cpu::BEQ ||
                     e.fn == &Cpu::BPL || e.fn == &Cpu::BMI || e.fn == &Cpu::BVC || e.fn == &Cpu::BVS;
    t.n_bytes = is_branch ? 2 : am_bytes(e.am);
    for (int i = 0; i < t.n_bytes; i++) {
        t.bytes[i] = bus_.read(s_.pc + i);
    }

    const char* mn = mnemonic(e.fn);
    auto am = e.am;
    uint8_t b1 = (t.n_bytes > 1) ? t.bytes[1] : 0;
    uint8_t b2 = (t.n_bytes > 2) ? t.bytes[2] : 0;
    uint16_t addr16 = b1 | (b2 << 8);

    t.unofficial = (mn[0] == '*') || is_unofficial_opcode(op);
    const char* name = (mn[0] == '*') ? mn + 1 : mn;

    // メモリ参照注釈用の peek（read は本書段階では副作用なし）
    auto peek = [&](uint16_t a) -> uint8_t { return bus_.read(a); };
    auto peek_zp16 = [&](uint8_t zp) -> uint16_t {
        // 6502 zero-page wrap-around
        return uint16_t(peek(zp)) | (uint16_t(peek(uint8_t(zp + 1))) << 8);
    };

    if (is_branch) {
        int8_t off = static_cast<int8_t>(b1);
        uint16_t target = uint16_t(s_.pc + 2 + off);
        std::snprintf(t.disasm, sizeof(t.disasm), "%s $%04X", name, target);
    } else if (am == &Cpu::am_imp) {
        if (e.fn == &Cpu::ASL_A) {
            std::snprintf(t.disasm, sizeof(t.disasm), "ASL A");
        } else if (e.fn == &Cpu::LSR_A) {
            std::snprintf(t.disasm, sizeof(t.disasm), "LSR A");
        } else if (e.fn == &Cpu::ROL_A) {
            std::snprintf(t.disasm, sizeof(t.disasm), "ROL A");
        } else if (e.fn == &Cpu::ROR_A) {
            std::snprintf(t.disasm, sizeof(t.disasm), "ROR A");
        } else {
            std::snprintf(t.disasm, sizeof(t.disasm), "%s", name);
        }
    } else if (am == &Cpu::am_imm) {
        std::snprintf(t.disasm, sizeof(t.disasm), "%s #$%02X", name, b1);
    } else if (am == &Cpu::am_zp) {
        std::snprintf(t.disasm, sizeof(t.disasm), "%s $%02X = %02X", name, b1, peek(b1));
    } else if (am == &Cpu::am_zpx) {
        uint8_t eff = uint8_t(b1 + s_.x);
        std::snprintf(t.disasm, sizeof(t.disasm), "%s $%02X,X @ %02X = %02X", name, b1, eff, peek(eff));
    } else if (am == &Cpu::am_zpy) {
        uint8_t eff = uint8_t(b1 + s_.y);
        std::snprintf(t.disasm, sizeof(t.disasm), "%s $%02X,Y @ %02X = %02X", name, b1, eff, peek(eff));
    } else if (am == &Cpu::am_abs) {
        if (e.fn == &Cpu::JMP || e.fn == &Cpu::JSR) {
            std::snprintf(t.disasm, sizeof(t.disasm), "%s $%04X", name, addr16);
        } else {
            std::snprintf(t.disasm, sizeof(t.disasm), "%s $%04X = %02X", name, addr16, peek(addr16));
        }
    } else if (am == &Cpu::am_abx) {
        uint16_t eff = uint16_t(addr16 + s_.x);
        std::snprintf(t.disasm, sizeof(t.disasm), "%s $%04X,X @ %04X = %02X", name, addr16, eff, peek(eff));
    } else if (am == &Cpu::am_aby) {
        uint16_t eff = uint16_t(addr16 + s_.y);
        std::snprintf(t.disasm, sizeof(t.disasm), "%s $%04X,Y @ %04X = %02X", name, addr16, eff, peek(eff));
    } else if (am == &Cpu::am_ind) {
        // JMP ($XXXX) — 6502 のページ跨ぎバグも再現
        uint16_t lo = addr16;
        uint16_t hi = (addr16 & 0xFF00) | uint8_t(addr16 + 1);
        uint16_t target = uint16_t(peek(lo)) | (uint16_t(peek(hi)) << 8);
        std::snprintf(t.disasm, sizeof(t.disasm), "%s ($%04X) = %04X", name, addr16, target);
    } else if (am == &Cpu::am_izx) {
        uint8_t ptr = uint8_t(b1 + s_.x);
        uint16_t eff = peek_zp16(ptr);
        std::snprintf(t.disasm, sizeof(t.disasm), "%s ($%02X,X) @ %02X = %04X = %02X", name, b1, ptr, eff, peek(eff));
    } else if (am == &Cpu::am_izy) {
        uint16_t base = peek_zp16(b1);
        uint16_t eff = uint16_t(base + s_.y);
        std::snprintf(t.disasm, sizeof(t.disasm), "%s ($%02X),Y = %04X @ %04X = %02X", name, b1, base, eff, peek(eff));
    } else if (am == &Cpu::am_rel) {
        int8_t off = static_cast<int8_t>(b1);
        uint16_t target = uint16_t(s_.pc + 2 + off);
        std::snprintf(t.disasm, sizeof(t.disasm), "%s $%04X", name, target);
    } else {
        std::snprintf(t.disasm, sizeof(t.disasm), "%s", name);
    }
}

void Cpu::print_trace(FILE* f, const TraceLine& t) {
    char ops[10] = "         ";
    for (int i = 0; i < t.n_bytes; i++) {
        std::snprintf(ops + i * 3, 4, "%02X ", t.bytes[i]);
    }
    ops[8] = ' ';
    ops[9] = '\0';
    // PPU 位置は CPU サイクル × 3 から導出（PPU 未実装段階のフォールバック）
    uint64_t ppu_clock = t.total_cycles * 3;
    int ppu_line = int((ppu_clock / 341) % 262);
    int ppu_dot = int(ppu_clock % 341);
    char prefix = t.unofficial ? '*' : ' ';
    std::fprintf(f,
                 "%04X  %-9s%c%-32s"
                 "A:%02X X:%02X Y:%02X P:%02X SP:%02X PPU:%3d,%3d CYC:%llu\n",
                 t.pc, ops, prefix, t.disasm,
                 t.before.a, t.before.x, t.before.y, t.before.p, t.before.s,
                 ppu_line, ppu_dot, (unsigned long long)t.total_cycles);
}

// ===== セーブステート（第 19 章）=====
void Cpu::serialize(std::ostream& s) const {
    wr_pod(s, s_);
    wr_pod(s, cycles_);
    wr_pod(s, total_cycles_);
    wr_pod(s, stall_);
    wr_pod(s, nmi_pending_);
    wr_pod(s, irq_pending_);
}
void Cpu::deserialize(std::istream& s) {
    rd_pod(s, s_);
    rd_pod(s, cycles_);
    rd_pod(s, total_cycles_);
    rd_pod(s, stall_);
    rd_pod(s, nmi_pending_);
    rd_pod(s, irq_pending_);
}

}  // namespace nes
