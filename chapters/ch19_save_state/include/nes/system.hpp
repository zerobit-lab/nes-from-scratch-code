#pragma once
#include <iosfwd>
#include <memory>
#include <string>
#include <vector>

#include "nes/apu.hpp"
#include "nes/bus.hpp"
#include "nes/cartridge.hpp"
#include "nes/controller.hpp"
#include "nes/cpu.hpp"
#include "nes/mapper.hpp"
#include "nes/ppu.hpp"

namespace nes {

class System {
public:
    // 画面の寸法（256x240 は NES のハード仕様）。framebuffer() はこのサイズで埋まる
    static constexpr int kWidth = 256;
    static constexpr int kHeight = 240;
    // 音声のサンプルレート。take_audio() はモノラル float で返す（Apu の決めごとの再公開）
    static constexpr int kSampleRate = Apu::kSampleRate;

    explicit System(const std::string& rom_path);
    ~System();

    void reset();
    void run_frame();  // 1 フレーム分（VBlank まで）進める

    void set_pad1(uint8_t btns) { pad1_.set_state(btns); }
    void set_pad2(uint8_t btns) { pad2_.set_state(btns); }

    const uint32_t* framebuffer() const { return ppu_->framebuffer(); }
    std::vector<float>& take_audio() { return apu_->take_samples(); }

    void save_sram();
    void load_sram();

    void save_state(const std::string& path);
    void load_state(const std::string& path);
    void save_state_to(std::ostream& f);    // ストリーム版（巻き戻しもこれを使う）
    void load_state_from(std::istream& f);

    // デバッグ用: パターンテーブル 2 枚をグレースケールで描く（out は 128x256）
    void debug_pattern_table(uint32_t* out);

private:
    std::string rom_path_;
    Cartridge cart_;
    std::unique_ptr<Mapper> mapper_;
    Controller pad1_, pad2_;
    std::unique_ptr<Bus> bus_;
    std::unique_ptr<Ppu> ppu_;
    std::unique_ptr<Apu> apu_;
    std::unique_ptr<Cpu> cpu_;
};

}  // namespace nes
