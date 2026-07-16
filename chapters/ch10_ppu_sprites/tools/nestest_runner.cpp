// tools/nestest_runner.cpp — nestest 自動テスト。my.log を出力し $0002/$0003 を確認する。docs/06-07 参照。
#include <cstdio>

#include "nes/bus.hpp"
#include "nes/cartridge.hpp"
#include "nes/cpu.hpp"
#include "nes/mapper.hpp"

int main(int argc, char** argv) {
    const char* rom = (argc > 1) ? argv[1] : "nestest.nes";
    auto cart = nes::Cartridge::load_ines(rom);
    auto mapper = nes::Mapper::create(cart);
    nes::Bus bus(*mapper);
    nes::Cpu cpu(bus);
    cpu.reset();
    cpu.set_pc(0xC000);       // 自動テストモードのエントリ
    cpu.set_total_cycles(7);  // 公式ログは 7 から始まる

    cpu.enable_trace(true);
    FILE* f = std::fopen("my.log", "w");
    for (int i = 0; i < 8991; i++) {
        cpu.step_with_trace_to(f);
    }
    std::fclose(f);

    uint8_t err1 = bus.read(0x0002);
    uint8_t err2 = bus.read(0x0003);
    std::printf("nestest result: %02X %02X  (expected 00 00)\n", err1, err2);
    return (err1 == 0 && err2 == 0) ? 0 : 1;
}
