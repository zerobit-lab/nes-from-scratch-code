#include "nes/system.hpp"

#include <cstdio>
#include <fstream>

#include "nes/serialize.hpp"

namespace nes {

System::System(const std::string& path) : rom_path_(path), cart_(Cartridge::load_ines(path)) {
    mapper_ = Mapper::create(cart_);
    bus_ = std::make_unique<Bus>(*mapper_);
    ppu_ = std::make_unique<Ppu>(*mapper_);
    apu_ = std::make_unique<Apu>(*bus_);
    cpu_ = std::make_unique<Cpu>(*bus_);

    bus_->attach_ppu(ppu_.get());
    bus_->attach_apu(apu_.get());
    bus_->attach_cpu(cpu_.get());
    bus_->attach_pads(&pad1_, &pad2_);
    ppu_->attach_cpu(cpu_.get());

    cpu_->reset();
    if (cart_.has_battery) {
        load_sram();
    }
}

System::~System() = default;

void System::reset() {
    cpu_->reset();
}

void System::run_frame() {
    while (true) {
        int c = cpu_->step();
        for (int i = 0; i < c * 3; ++i) {
            ppu_->step();
        }
        for (int i = 0; i < c; ++i) {
            apu_->step_cpu_cycle();
        }
        if (apu_->irq_pending()) {
            cpu_->trigger_irq();
        }
        if (mapper_->irq_pending()) {
            cpu_->trigger_irq();
            mapper_->clear_irq();
        }
        if (ppu_->frame_ready()) {
            break;
        }
    }
}

void System::save_sram() {
    if (!cart_.has_battery || cart_.sram.empty()) {
        return;
    }
    std::ofstream f(rom_path_ + ".sav", std::ios::binary);
    f.write(reinterpret_cast<const char*>(cart_.sram.data()), static_cast<std::streamsize>(cart_.sram.size()));
}
void System::load_sram() {
    if (!cart_.has_battery || cart_.sram.empty()) {
        return;
    }
    std::ifstream f(rom_path_ + ".sav", std::ios::binary);
    if (!f) {
        return;
    }
    f.read(reinterpret_cast<char*>(cart_.sram.data()), static_cast<std::streamsize>(cart_.sram.size()));
}

// セーブステート（第 19 章）。マシン全体の状態を先頭から順に流す。
// 書く順と読む順を完全に対称に保つのが唯一のルール。
constexpr uint32_t kMagic = 0x53454E4D;  // 'MNES'
constexpr uint32_t kVersion = 1;
void System::save_state(const std::string& path) {
    std::ofstream f(path, std::ios::binary);
    if (!f) {
        return;
    }
    save_state_to(f);
}
void System::load_state(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        return;  // まだセーブが無い（F5 の前に F8）などは黙って無視
    }
    load_state_from(f);
}
void System::save_state_to(std::ostream& f) {
    wr_pod(f, kMagic);
    wr_pod(f, kVersion);
    cpu_->serialize(f);
    ppu_->serialize(f);
    apu_->serialize(f);
    pad1_.serialize(f);
    pad2_.serialize(f);
    wr_pod(f, bus_->ram());  // ワーク RAM 2KB（既存の ram() アクセサで読める）
    mapper_->serialize(f);
    // SRAM と CHR-RAM はマッパーの種類によらずここでまとめて流す
    if (!cart_.sram.empty()) {
        f.write(reinterpret_cast<const char*>(cart_.sram.data()),
                static_cast<std::streamsize>(cart_.sram.size()));
    }
    if (!cart_.chr_ram.empty()) {
        f.write(reinterpret_cast<const char*>(cart_.chr_ram.data()),
                static_cast<std::streamsize>(cart_.chr_ram.size()));
    }
}
void System::load_state_from(std::istream& f) {
    uint32_t magic = 0, version = 0;
    rd_pod(f, magic);
    rd_pod(f, version);
    if (magic != kMagic || version != kVersion) {
        std::fprintf(stderr, "load_state: 未知の形式です\n");
        return;
    }
    cpu_->deserialize(f);
    ppu_->deserialize(f);
    apu_->deserialize(f);
    pad1_.deserialize(f);
    pad2_.deserialize(f);
    rd_pod(f, bus_->ram());
    mapper_->deserialize(f);
    if (!cart_.sram.empty()) {
        f.read(reinterpret_cast<char*>(cart_.sram.data()),
               static_cast<std::streamsize>(cart_.sram.size()));
    }
    if (!cart_.chr_ram.empty()) {
        f.read(reinterpret_cast<char*>(cart_.chr_ram.data()),
               static_cast<std::streamsize>(cart_.chr_ram.size()));
    }
}

// デバッグ用（第 19 章）: パターンテーブル $0000-$1FFF の 512 タイルを
// 2bpp のグレースケールで描く。上半分が $0000（テーブル 0）、下半分が $1000。
void System::debug_pattern_table(uint32_t* out) {
    static const uint32_t kGray[4] = {0xFF000000, 0xFF555555, 0xFFAAAAAA, 0xFFFFFFFF};
    for (int table = 0; table < 2; table++) {
        for (int tile = 0; tile < 256; tile++) {
            int tx = tile % 16, ty = tile / 16;
            for (int y = 0; y < 8; y++) {
                uint16_t addr = static_cast<uint16_t>(table * 0x1000 + tile * 16 + y);
                uint8_t lo = mapper_->ppu_read(addr);
                uint8_t hi = mapper_->ppu_read(addr + 8);
                for (int x = 0; x < 8; x++) {
                    int bit = 7 - x;
                    uint8_t c = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                    int px = tx * 8 + x;
                    int py = table * 128 + ty * 8 + y;
                    out[py * 128 + px] = kGray[c];
                }
            }
        }
    }
}

}  // namespace nes
