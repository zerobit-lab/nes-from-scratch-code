#pragma once
#include <cstdint>
#include <iosfwd>
#include <vector>

namespace nes {

class Bus;

class Apu {
public:
    // 出力サンプルレート（Hz）。take_samples() はモノラル float をこのレートで返す
    static constexpr int kSampleRate = 44100;

    explicit Apu(Bus& bus) : bus_(bus) { pulse2_.channel_two = true; }

    void write(uint16_t addr, uint8_t v);      // $4000-$4013
    uint8_t read_status();                     // $4015 読み出し
    void write_status(uint8_t v);              // $4015 書き込み
    void write_frame_counter(uint8_t v);       // $4017 書き込み

    void step_cpu_cycle();                     // CPU 1 サイクルぶん進める
    bool irq_pending() const { return frame_irq_ || dmc_.irq_pending; }
    void clear_frame_irq() { frame_irq_ = false; }

    std::vector<float>& take_samples() { return sample_buffer_; }

    void serialize(std::ostream& s) const;  // セーブステート（第 19 章）
    void deserialize(std::istream& s);

private:
    void clock_quarter_frame();
    void clock_half_frame();
    void clock_frame_counter();
    float mix_sample();

    // 矩形波チャンネル。メンバは §15.2 の 4 要素（Timer / Length / Envelope / Sweep）に対応。
    // 共通パターン：「X_period = 設定値（リロード値）、X（timer / div）= 現在のカウントダウン残り」。
    struct Pulse {
        // -- 波形（音の高さと音色。$4002-$4003）--
        uint8_t duty = 0, duty_pos = 0;        // duty=音色(4種) / duty_pos=8ステップ波形の現在位置
        uint16_t timer = 0, timer_period = 0;  // timerが 0 になるたびに波形が 1 ステップ進む
        // -- 音の長さ（length counter。$4003 / $4015）--
        uint8_t length = 0;  // 残り音長。0 になると無音
        bool enabled = false, length_halt = false, constant_volume = false;
        // -- 音量（エンベロープ = 自動減衰。$4000）--
        uint8_t volume = 0;           // constant_volume 時の固定音量
        bool envelope_start = false;  // $4003 書き込みで立ち、次の quarter frame で減衰を初期化
        uint8_t envelope_period = 0, envelope_div = 0, envelope_decay = 0;  // decay が実際の音量(15→0)
        // -- スイープ（音程の自動変化。$4001）--
        bool sweep_enable = false, sweep_negate = false, sweep_reload = false;
        uint8_t sweep_period = 0, sweep_shift = 0, sweep_div = 0;
        bool channel_two = false;  // pulse2 は sweep negate 時の +1 補正がない
        // クロック群：呼び出し周期がそれぞれ違う（§15.5 のフレームカウンタが叩く）
        void clock_timer();     // CPU 2 クロックに 1 回：波形を進める
        void clock_envelope();  // quarter frame：音量減衰
        void clock_length();    // half frame：音長カウントダウン
        void clock_sweep();     // half frame：音程変化
        uint8_t output() const;  // 今この瞬間の出力値（0-15）
    };
    // 三角波。length/enabled は Pulse と同じ仕組み。エンベロープの代わりに
    // linear counter（より細かい音長制御）を持つ。
    struct Triangle {
        uint16_t timer = 0, timer_period = 0;
        uint8_t length = 0;
        bool length_halt = false;  // = control flag
        uint8_t linear = 0, linear_reload = 0;
        bool linear_reload_flag = false;
        uint8_t seq_pos = 0;  // 32 ステップ三角波シーケンスの現在位置
        bool enabled = false;
        void clock_timer();
        void clock_linear();
        void clock_length();
        uint8_t output() const;
    };
    // ノイズ。波形テーブルの代わりに LFSR（線形帰還シフトレジスタ）が擬似乱数を作る。
    // length/envelope は Pulse と同じ仕組み。
    struct Noise {
        uint16_t timer = 0, timer_period = 4;
        uint16_t lfsr = 1;
        bool mode = false, enabled = false, length_halt = false, constant_volume = false;
        uint8_t volume = 0, length = 0;
        bool envelope_start = false;
        uint8_t envelope_period = 0, envelope_div = 0, envelope_decay = 0;
        void clock_timer();
        void clock_envelope();
        void clock_length();
        uint8_t output() const;
    };
    // DMC（サンプル再生）。メモリから 1 バイトずつ DMA 読みし、
    // 1 bit ずつ output_level を ±2 するデルタ変調。
    struct Dmc {
        uint16_t timer = 0, timer_period = 428;
        uint8_t output_level = 0;  // 0-127
        uint8_t shift = 0, bits_left = 8, buffer = 0;
        bool buffer_empty = true;
        bool silence = true;  // 再生データが無い間は ±2 を止める（実機の silence フラグ）
        uint16_t sample_addr_base = 0xC000, sample_len = 1;
        uint16_t cur_addr = 0, bytes_left = 0;
        bool loop = false, irq_enable = false, irq_pending = false, enabled = false;
        void clock_timer(Bus* bus);
        void restart() {
            cur_addr = sample_addr_base;
            bytes_left = sample_len;
        }
        uint8_t output() const { return output_level; }
    };

    Bus& bus_;
    Pulse pulse1_{}, pulse2_{};
    Triangle triangle_{};
    Noise noise_{};
    Dmc dmc_{};

    uint64_t cpu_cycle_count_ = 0;  // 偶数サイクルだけ timer を進めるための通算カウンタ
    int frame_step_ = 0;            // フレームカウンタの現在 step
    int frame_step_cycle_ = 0;      // 現在 step 内の経過 CPU サイクル
    bool mode_4step_ = true;        // $4017 bit7：0=4-step / 1=5-step
    bool irq_inhibit_ = false;      // $4017 bit6：フレーム IRQ 抑制
    bool frame_irq_ = false;        // 4-step 最終 step で立つ IRQ フラグ

    struct LowPass {
        float prev = 0;
        float alpha = 0.136f;  // = exp(-2π×14000/44100)。実機出力段の一次ローパス 14kHz 相当
        float process(float x) {
            prev = prev * alpha + x * (1 - alpha);
            return prev;
        }
    };

    LowPass low_pass_{};
    double sample_acc_ = 0;  // 出力タイミング用の分数アキュムレータ
    float mix_acc_ = 0;      // 平均化リサンプリング用: 出力の積算
    int mix_n_ = 0;          // 平均化リサンプリング用: 積算サンプル数
    std::vector<float> sample_buffer_;  // main.cpp が SDL Audio に流すサンプル置き場
};

}  // namespace nes
