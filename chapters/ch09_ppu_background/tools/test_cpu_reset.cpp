// tools/test_cpu_reset.cpp
#include <cstdio>
#include "nes/cartridge.hpp"
#include "nes/cpu.hpp"
#include "nes/bus.hpp"
#include "nes/mapper.hpp"

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s rom.nes\n", argv[0]);
        return 1;
    }

    auto cart = nes::Cartridge::load_ines(argv[1]);
    auto mapper = nes::Mapper::create(cart);
    nes::Bus bus(*mapper);
    nes::Cpu cpu(bus);

    cpu.reset();
    auto& s = cpu.state();
    std::printf("RESET complete!\n");
    std::printf("  PC = $%04X\n", s.pc);
    std::printf("  S  = $%02X\n", s.s);
    std::printf("  P  = $%02X\n", s.p);

    // step() を数回呼んでみる（命令は未実装なのでまだ正しく動かない）
    std::printf("\nCalling step() 3 times (instructions not yet implemented):\n");
    for (int i = 0; i < 3; ++i) {
        cpu.step();
        std::printf("  step %d: PC=$%04X\n", i + 1, cpu.state().pc);
    }

    return 0;
}
