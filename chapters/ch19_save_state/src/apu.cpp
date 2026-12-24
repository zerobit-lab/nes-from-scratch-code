// APU 実装（第 17 章: 非線形ミキサ + ローパス + 平均化リサンプリング）。docs/15-17 参照。
#include "nes/apu.hpp"

#include "nes/bus.hpp"
#include "nes/serialize.hpp"

namespace nes {

namespace {
// $4003 などの上位 5bit → 音長（half frame = 1/120 秒単位）。
// 偶数インデックス=音価系列（16分〜全音符・付点・3連×2 テンポ）、
// 奇数インデックス=線形（値 = インデックス−1。例外: 1 → 最長の 254）。docs/15 参照。
constexpr uint8_t kLengthTable[32] = {
    10, 254, 20, 2,  40, 4,  80, 6,  160, 8,  60, 10, 14, 12, 26, 14,
    12, 16,  24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30,
};
constexpr uint8_t kPulseDuty[4][8] = {
    {0, 1, 0, 0, 0, 0, 0, 0},  // 12.5%
    {0, 1, 1, 0, 0, 0, 0, 0},  // 25%
    {0, 1, 1, 1, 1, 0, 0, 0},  // 50%
    {1, 0, 0, 1, 1, 1, 1, 1},  // 25% negated
};
constexpr uint8_t kTriSeq[32] = {
    15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15,
};
constexpr uint16_t kNoisePeriod[16] = {
    4, 8, 16, 32, 64, 96, 128, 160, 202, 254, 380, 508, 762, 1016, 2034, 4068,
};
constexpr uint16_t kDmcRate[16] = {
    428, 380, 340, 320, 286, 254, 226, 214, 190, 160, 142, 128, 106, 84, 72, 54,
};
}  // namespace

void Apu::Pulse::clock_timer() {
    if (timer == 0) {
        timer = timer_period;
        duty_pos = (duty_pos + 1) & 7;
    } else {
        timer--;
    }
}
void Apu::Pulse::clock_envelope() {
    if (envelope_start) {
        envelope_start = false;
        envelope_decay = 15;
        envelope_div = envelope_period;
    } else if (envelope_div == 0) {
        envelope_div = envelope_period;
        if (envelope_decay > 0) {
            envelope_decay--;
        } else if (length_halt) {
            envelope_decay = 15;  // loop flag
        }
    } else {
        envelope_div--;
    }
}
void Apu::Pulse::clock_length() {
    if (!length_halt && length > 0) {
        length--;
    }
}
void Apu::Pulse::clock_sweep() {
    if (sweep_div == 0 && sweep_enable && sweep_shift > 0) {
        uint16_t delta = timer_period >> sweep_shift;
        if (sweep_negate) {
            timer_period -= delta + (channel_two ? 0 : 1);
        } else {
            timer_period += delta;
        }
    }
    if (sweep_div == 0 || sweep_reload) {
        sweep_div = sweep_period;
        sweep_reload = false;
    } else {
        sweep_div--;
    }
}
uint8_t Apu::Pulse::output() const {
    if (!enabled || length == 0) {
        return 0;
    }
    if (timer_period < 8 || timer_period > 0x7FF) {
        return 0;  // ミュート条件（実機仕様）
    }
    if (kPulseDuty[duty][duty_pos] == 0) {
        return 0;
    }
    return constant_volume ? volume : envelope_decay;
}

void Apu::Triangle::clock_timer() {
    if (timer_period < 2) {
        return;  // 高すぎる音は鳴らさない
    }
    if (timer == 0) {
        timer = timer_period;
        if (length > 0 && linear > 0) {
            seq_pos = (seq_pos + 1) & 31;
        }
    } else {
        timer--;
    }
}
void Apu::Triangle::clock_linear() {
    if (linear_reload_flag) {
        linear = linear_reload;
    } else if (linear > 0) {
        linear--;
    }
    if (!length_halt) {
        linear_reload_flag = false;
    }
}
void Apu::Triangle::clock_length() {
    if (!length_halt && length > 0) {
        length--;
    }
}
uint8_t Apu::Triangle::output() const {
    return (timer_period < 2) ? 0 : kTriSeq[seq_pos];
}

void Apu::Noise::clock_timer() {
    if (timer == 0) {
        timer = timer_period;
        uint16_t bit = mode ? ((lfsr >> 6) & 1) : ((lfsr >> 1) & 1);
        uint16_t fb = (lfsr & 1) ^ bit;
        lfsr = (lfsr >> 1) | (fb << 14);
    } else {
        timer--;
    }
}
void Apu::Noise::clock_envelope() {
    if (envelope_start) {
        envelope_start = false;
        envelope_decay = 15;
        envelope_div = envelope_period;
    } else if (envelope_div == 0) {
        envelope_div = envelope_period;
        if (envelope_decay > 0) {
            envelope_decay--;
        } else if (length_halt) {
            envelope_decay = 15;
        }
    } else {
        envelope_div--;
    }
}
void Apu::Noise::clock_length() {
    if (!length_halt && length > 0) {
        length--;
    }
}
uint8_t Apu::Noise::output() const {
    if (!enabled || length == 0) {
        return 0;
    }
    if (lfsr & 1) {
        return 0;
    }
    return constant_volume ? volume : envelope_decay;
}

void Apu::Dmc::clock_timer(Bus* bus) {
    if (timer == 0) {
        timer = timer_period;
        if (!silence) {  // 弾切れ中は output_level を保持したまま黙る（±2 しない）
            if (shift & 1) {
                if (output_level <= 125) {
                    output_level += 2;
                }
            } else {
                if (output_level >= 2) {
                    output_level -= 2;
                }
            }
        }
        shift >>= 1;
        bits_left--;
        if (bits_left == 0) {  // 8bit 使い切った → 次のバイトを装填
            bits_left = 8;
            if (buffer_empty) {
                silence = true;  // バッファが空 → 無音サイクル
            } else {
                silence = false;
                shift = buffer;
                buffer_empty = true;
            }
        }
        if (buffer_empty && bytes_left > 0) {
            buffer = bus->read(cur_addr);
            buffer_empty = false;
            cur_addr = cur_addr == 0xFFFF ? 0x8000 : cur_addr + 1;
            bytes_left--;
            if (bytes_left == 0) {
                if (loop) {
                    restart();
                } else if (irq_enable) {
                    irq_pending = true;
                }
            }
            // 実機は DMA で CPU を 1-4 サイクル止めるが、簡易実装では省略
        }
    } else {
        timer--;
    }
}

void Apu::write(uint16_t addr, uint8_t v) {
    switch (addr) {
    case 0x4000:
    case 0x4004: {
        Pulse& p = (addr == 0x4000) ? pulse1_ : pulse2_;
        p.duty = (v >> 6) & 3;
        p.length_halt = v & 0x20;
        p.constant_volume = v & 0x10;
        p.volume = v & 0x0F;
        p.envelope_period = v & 0x0F;
    } break;
    case 0x4001:
    case 0x4005: {
        Pulse& p = (addr == 0x4001) ? pulse1_ : pulse2_;
        p.sweep_enable = v & 0x80;
        p.sweep_period = (v >> 4) & 7;
        p.sweep_negate = v & 0x08;
        p.sweep_shift = v & 7;
        p.sweep_reload = true;
    } break;
    case 0x4002:
    case 0x4006: {
        Pulse& p = (addr == 0x4002) ? pulse1_ : pulse2_;
        p.timer_period = (p.timer_period & 0x0700) | v;
    } break;
    case 0x4003:
    case 0x4007: {
        Pulse& p = (addr == 0x4003) ? pulse1_ : pulse2_;
        p.timer_period = (p.timer_period & 0x00FF) | ((v & 7) << 8);
        if (p.enabled) {
            p.length = kLengthTable[(v >> 3) & 0x1F];
        }
        p.duty_pos = 0;
        p.envelope_start = true;
    } break;
    case 0x4008:
        triangle_.length_halt = v & 0x80;
        triangle_.linear_reload = v & 0x7F;
        break;
    case 0x400A:
        triangle_.timer_period = (triangle_.timer_period & 0x0700) | v;
        break;
    case 0x400B:
        triangle_.timer_period = (triangle_.timer_period & 0x00FF) | ((v & 7) << 8);
        if (triangle_.enabled) {
            triangle_.length = kLengthTable[(v >> 3) & 0x1F];
        }
        triangle_.linear_reload_flag = true;
        break;
    case 0x400C:
        noise_.length_halt = v & 0x20;
        noise_.constant_volume = v & 0x10;
        noise_.volume = v & 0x0F;
        noise_.envelope_period = v & 0x0F;
        break;
    case 0x400E:
        noise_.mode = v & 0x80;
        noise_.timer_period = kNoisePeriod[v & 0x0F];
        break;
    case 0x400F:
        if (noise_.enabled) {
            noise_.length = kLengthTable[(v >> 3) & 0x1F];
        }
        noise_.envelope_start = true;
        break;
    case 0x4010:
        dmc_.irq_enable = v & 0x80;
        dmc_.loop = v & 0x40;
        dmc_.timer_period = kDmcRate[v & 0x0F];
        if (!dmc_.irq_enable) {
            dmc_.irq_pending = false;
        }
        break;
    case 0x4011:
        dmc_.output_level = v & 0x7F;
        break;
    case 0x4012:
        dmc_.sample_addr_base = 0xC000 | (v << 6);
        break;
    case 0x4013:
        dmc_.sample_len = (v << 4) + 1;
        break;
    }
}

uint8_t Apu::read_status() {
    uint8_t r = 0;
    if (pulse1_.length > 0) {
        r |= 0x01;
    }
    if (pulse2_.length > 0) {
        r |= 0x02;
    }
    if (triangle_.length > 0) {
        r |= 0x04;
    }
    if (noise_.length > 0) {
        r |= 0x08;
    }
    if (dmc_.bytes_left > 0) {
        r |= 0x10;
    }
    if (frame_irq_) {
        r |= 0x40;
    }
    if (dmc_.irq_pending) {
        r |= 0x80;
    }
    frame_irq_ = false;  // 読むとフレーム IRQ はクリア
    return r;
}

void Apu::write_status(uint8_t v) {
    pulse1_.enabled = v & 0x01;
    if (!pulse1_.enabled) {
        pulse1_.length = 0;
    }
    pulse2_.enabled = v & 0x02;
    if (!pulse2_.enabled) {
        pulse2_.length = 0;
    }
    triangle_.enabled = v & 0x04;
    if (!triangle_.enabled) {
        triangle_.length = 0;
    }
    noise_.enabled = v & 0x08;
    if (!noise_.enabled) {
        noise_.length = 0;
    }
    dmc_.enabled = v & 0x10;
    if (!dmc_.enabled) {
        dmc_.bytes_left = 0;
    } else if (dmc_.bytes_left == 0) {
        dmc_.restart();
    }
    dmc_.irq_pending = false;
}

void Apu::write_frame_counter(uint8_t v) {
    mode_4step_ = !(v & 0x80);
    irq_inhibit_ = v & 0x40;
    if (irq_inhibit_) {
        frame_irq_ = false;
    }
    frame_step_cycle_ = 0;
    frame_step_ = 0;

    // 5-step モードへの切り替え時は quarter/half frame を即時クロックする
    // （実機仕様。これが無いと曲終わりのジングル後に音が残る）
    if (!mode_4step_) {
        clock_quarter_frame();
        clock_half_frame();
    }
}

void Apu::clock_quarter_frame() {
    pulse1_.clock_envelope();
    pulse2_.clock_envelope();
    triangle_.clock_linear();
    noise_.clock_envelope();
}
void Apu::clock_half_frame() {
    pulse1_.clock_length();
    pulse1_.clock_sweep();
    pulse2_.clock_length();
    pulse2_.clock_sweep();
    triangle_.clock_length();
    noise_.clock_length();
}
void Apu::clock_frame_counter() {
    frame_step_cycle_++;
    int step = -1;
    if (mode_4step_) {
        if (frame_step_cycle_ == 7457) {
            step = 0;
        } else if (frame_step_cycle_ == 14913) {
            step = 1;
        } else if (frame_step_cycle_ == 22371) {
            step = 2;
        } else if (frame_step_cycle_ == 29829) {
            step = 3;
            if (!irq_inhibit_) {
                frame_irq_ = true;
            }
            frame_step_cycle_ = 0;
        }
    } else {
        // 5-step モード。29829 サイクル目は「何も起きない」のが実機仕様（分岐なしは意図的）
        if (frame_step_cycle_ == 7457) {
            step = 0;
        } else if (frame_step_cycle_ == 14913) {
            step = 1;
        } else if (frame_step_cycle_ == 22371) {
            step = 2;
        } else if (frame_step_cycle_ == 37281) {
            step = 4;
            frame_step_cycle_ = 0;
        }
    }
    if (step == 0 || step == 2) {
        clock_quarter_frame();
    }
    if (step == 1 || step == 3 || step == 4) {
        clock_half_frame();
        clock_quarter_frame();
    }
}

float Apu::mix_sample() {
    // 実機相当の非線形ミキサ（NESdev wiki の実測式）
    float p = 0;
    int sum = pulse1_.output() + pulse2_.output();
    if (sum > 0) {
        p = 95.88f / (8128.0f / sum + 100.0f);
    }
    float tnd = 0;
    float t = triangle_.output() / 8227.0f;
    float n = noise_.output() / 12241.0f;
    float d = dmc_.output() / 22638.0f;
    if (t + n + d > 0) {
        tnd = 159.79f / (1.0f / (t + n + d) + 100.0f);
    }
    return p + tnd;  // 0..~1
}

void Apu::step_cpu_cycle() {
    if ((cpu_cycle_count_ & 1) == 0) {
        pulse1_.clock_timer();
        pulse2_.clock_timer();
    }
    triangle_.clock_timer();
    noise_.clock_timer();
    dmc_.clock_timer(&bus_);
    clock_frame_counter();
    cpu_cycle_count_++;

    // 平均化リサンプリング: 毎 CPU サイクルの出力を積算し、
    // 約 40.58 サイクルごと（44.1kHz 換算）に平均値を 1 サンプル出力する。
    // mix_n_ はサンプルごとに 40 か 41 になる。
    static constexpr double kCpuPerSample = 1789773.0 / kSampleRate;  // ≈ 40.58
    mix_acc_ += mix_sample();
    mix_n_++;
    sample_acc_ += 1.0;
    if (sample_acc_ >= kCpuPerSample) {
        sample_acc_ -= kCpuPerSample;
        sample_buffer_.push_back(low_pass_.process(mix_acc_ / mix_n_));
        mix_acc_ = 0;
        mix_n_ = 0;
    }
}

// ===== セーブステート（第 19 章）=====
// 各チャンネル struct はスカラーだけの POD なので丸ごと流せる。
void Apu::serialize(std::ostream& s) const {
    wr_pod(s, pulse1_);
    wr_pod(s, pulse2_);
    wr_pod(s, triangle_);
    wr_pod(s, noise_);
    wr_pod(s, dmc_);
    wr_pod(s, cpu_cycle_count_);
    wr_pod(s, frame_step_);
    wr_pod(s, frame_step_cycle_);
    wr_pod(s, mode_4step_);
    wr_pod(s, irq_inhibit_);
    wr_pod(s, frame_irq_);
    wr_pod(s, low_pass_);
    wr_pod(s, sample_acc_);
    wr_pod(s, mix_acc_);
    wr_pod(s, mix_n_);
}
void Apu::deserialize(std::istream& s) {
    rd_pod(s, pulse1_);
    rd_pod(s, pulse2_);
    rd_pod(s, triangle_);
    rd_pod(s, noise_);
    rd_pod(s, dmc_);
    rd_pod(s, cpu_cycle_count_);
    rd_pod(s, frame_step_);
    rd_pod(s, frame_step_cycle_);
    rd_pod(s, mode_4step_);
    rd_pod(s, irq_inhibit_);
    rd_pod(s, frame_irq_);
    rd_pod(s, low_pass_);
    rd_pod(s, sample_acc_);
    rd_pod(s, mix_acc_);
    rd_pod(s, mix_n_);
    sample_buffer_.clear();  // 未回収のサンプルは捨てる（二重再生防止）
}

}  // namespace nes
