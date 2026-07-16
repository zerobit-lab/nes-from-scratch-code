// APU 実装（第 15 章: フレームカウンタ + 矩形波 2ch）。docs/15 参照。
#include "nes/apu.hpp"

#include "nes/bus.hpp"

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
    default:
        break;  // $4008-$4013 は第 16 章で実装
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
    if (frame_irq_) {
        r |= 0x40;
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
}
void Apu::clock_half_frame() {
    pulse1_.clock_length();
    pulse1_.clock_sweep();
    pulse2_.clock_length();
    pulse2_.clock_sweep();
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
    // 線形ミキサ（簡易）。実機相当の非線形ミキサは第 17 章。
    uint8_t p1 = pulse1_.output();
    uint8_t p2 = pulse2_.output();
    return (p1 + p2) / 30.0f;
}

void Apu::step_cpu_cycle() {
    if ((cpu_cycle_count_ & 1) == 0) {
        pulse1_.clock_timer();
        pulse2_.clock_timer();
    }
    clock_frame_counter();
    cpu_cycle_count_++;

    static constexpr double kCpuPerSample = 1789773.0 / kSampleRate;  // ≈ 40.58
    sample_acc_ += 1.0;
    if (sample_acc_ >= kCpuPerSample) {
        sample_acc_ -= kCpuPerSample;
        sample_buffer_.push_back(mix_sample());
    }
}

}  // namespace nes
