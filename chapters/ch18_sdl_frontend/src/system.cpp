#include "nes/system.hpp"

#include <fstream>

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

void System::save_state(const std::string&) {}
void System::load_state(const std::string&) {}

}  // namespace nes
