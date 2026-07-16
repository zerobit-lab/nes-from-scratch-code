#pragma once
#include <array>
#include <cstdint>

namespace nes {

class Cpu;
class Ppu;
class Apu;
class Mapper;
class Controller;

class Bus {
public:
    explicit Bus(Mapper& m) : mapper_(m) {}

    void attach_cpu(Cpu* c) { cpu_ = c; }
    void attach_ppu(Ppu* p) { ppu_ = p; }
    void attach_apu(Apu* a) { apu_ = a; }
    void attach_pads(Controller* p1, Controller* p2) {
        pad1_ = p1;
        pad2_ = p2;
    }

    uint8_t read(uint16_t addr);
    void write(uint16_t addr, uint8_t v);

    Mapper& mapper() { return mapper_; }

    const std::array<uint8_t, 2048>& ram() const { return ram_; }
    std::array<uint8_t, 2048>& ram() { return ram_; }

private:
    std::array<uint8_t, 2048> ram_{};
    Mapper& mapper_;
    Cpu* cpu_ = nullptr;
    Ppu* ppu_ = nullptr;
    Apu* apu_ = nullptr;
    Controller* pad1_ = nullptr;
    Controller* pad2_ = nullptr;
};

}  // namespace nes
