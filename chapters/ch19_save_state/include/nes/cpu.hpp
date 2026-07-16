#pragma once
#include <cstdint>
#include <cstdio>
#include <iosfwd>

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

    void trigger_nmi() { nmi_pending_ = true; }
    void trigger_irq() { irq_pending_ = true; }
    void add_stall(int n) { stall_ += n; }

    const CpuState& state() const { return s_; }
    uint64_t total_cycles() const { return total_cycles_; }
    void set_pc(uint16_t pc) { s_.pc = pc; }
    void set_total_cycles(uint64_t c) { total_cycles_ = c; }

    void serialize(std::ostream& s) const;  // セーブステート（第 19 章）
    void deserialize(std::istream& s);

    struct TraceLine {
        uint16_t pc;
        uint8_t bytes[3];
        int n_bytes;
        bool unofficial;       // 非公式 opcode なら true (出力時に `*` プレフィックス)
        char disasm[48];       // izx/izy の注釈付きで 30 文字超のことがあるため広めに取る
        CpuState before;
        uint64_t total_cycles;
    };

    void enable_trace(bool on) { tracing_ = on; }
    void step_with_trace_to(FILE* f);
    const TraceLine& last_trace() const { return last_trace_; }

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
    Operand am_imp();

    void LDA(Operand);
    void LDX(Operand);
    void LDY(Operand);
    void STA(Operand);
    void STX(Operand);
    void STY(Operand);
    void TAX(Operand);
    void TAY(Operand);
    void TXA(Operand);
    void TYA(Operand);
    void TSX(Operand);
    void TXS(Operand);
    void ADC(Operand);
    void SBC(Operand);
    void AND(Operand);
    void ORA(Operand);
    void EOR(Operand);
    void CMP(Operand);
    void CPX(Operand);
    void CPY(Operand);
    void ASL(Operand);
    void LSR(Operand);
    void ROL(Operand);
    void ROR(Operand);
    void ASL_A(Operand);
    void LSR_A(Operand);
    void ROL_A(Operand);
    void ROR_A(Operand);
    void INC(Operand);
    void DEC(Operand);
    void INX(Operand);
    void INY(Operand);
    void DEX(Operand);
    void DEY(Operand);
    void BCC(Operand);
    void BCS(Operand);
    void BEQ(Operand);
    void BNE(Operand);
    void BMI(Operand);
    void BPL(Operand);
    void BVC(Operand);
    void BVS(Operand);
    void JMP(Operand);
    void JSR(Operand);
    void RTS(Operand);
    void RTI(Operand);
    void PHA(Operand);
    void PHP(Operand);
    void PLA(Operand);
    void PLP(Operand);
    void CLC(Operand);
    void SEC(Operand);
    void CLI(Operand);
    void SEI(Operand);
    void CLV(Operand);
    void CLD(Operand);
    void SED(Operand);
    void BIT(Operand);
    void BRK(Operand);
    void NOP(Operand);
    void LAX(Operand);
    void SAX(Operand);
    void DCP(Operand);
    void ISB(Operand);
    void SLO(Operand);
    void RLA(Operand);
    void SRE(Operand);
    void RRA(Operand);
    void XXX(Operand);

    void cmp_impl(uint8_t reg, Operand o);
    void branch_if(bool cond);
    void service_interrupt(uint16_t vec);

    Bus& bus_;
    CpuState s_;
    int cycles_ = 0;
    uint64_t total_cycles_ = 0;
    int stall_ = 0;
    bool nmi_pending_ = false;
    bool irq_pending_ = false;

    bool tracing_ = false;
    TraceLine last_trace_{};

    void build_trace();
    void print_trace(FILE* f, const TraceLine& t);

    // テーブルからバイト数・ニーモニックを求める補助（build_trace() 用）
    static int am_bytes(Operand (Cpu::*am)());
    static const char* mnemonic(void (Cpu::*fn)(Operand));

    struct OpEntry {
        void (Cpu::*fn)(Operand);
        Operand (Cpu::*am)();
        int base_cycles;
        bool extra_on_cross;
    };
    static const OpEntry kTable[256];
};

}  // namespace nes
