#include <SDL2/SDL.h>
#include <cstdio>

#include "nes/bus.hpp"
#include "nes/cartridge.hpp"
#include "nes/cpu.hpp"
#include "nes/mapper.hpp"
#include "nes/ppu.hpp"

constexpr int kNesWidth = 256;
constexpr int kNesHeight = 240;
constexpr int kScale = 3;

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: nes <rom>\n");
        return 1;
    }
    auto cart = nes::Cartridge::load_ines(argv[1]);

    // 第 2 章で確かめたカートリッジ情報
    std::printf("PRG: %zu KB\n", cart.prg_rom.size() / 1024);
    std::printf("CHR: %zu KB\n", cart.chr_rom.size() / 1024);
    std::printf("Mapper: %u\n", cart.mapper_id);
    std::printf("Mirroring: %d\n", static_cast<int>(cart.mirroring));

    auto mapper = nes::Mapper::create(cart);
    nes::Bus bus(*mapper);

    nes::Cpu cpu(bus);
    cpu.reset();

    nes::Ppu ppu(*mapper);
    bus.attach_ppu(&ppu);
    bus.attach_cpu(&cpu);  // OAM DMA で cpu_->add_stall() を呼ぶため必須（8.11 参照）
    ppu.attach_cpu(&cpu);  // VBlank で NMI を CPU に送るため必須

    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }

    SDL_Window* win =
        SDL_CreateWindow("NES", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                         kNesWidth * kScale, kNesHeight * kScale, 0);
    SDL_Renderer* ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED);

    bool running = true;
    while (running) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) {
                running = false;
            }
            if (ev.type == SDL_KEYDOWN && ev.key.keysym.sym == SDLK_ESCAPE) {
                running = false;
            }
        }

        // 1 frame 進める（frame_ready になるまで CPU→PPU を回す）
        while (true) {
            int c = cpu.step();
            for (int i = 0; i < c * 3; i++) {
                ppu.step();
            }
            if (ppu.frame_ready()) {
                break;
            }
        }

        // この章ではまだ PPU が絵を作らないので、画面は黒のまま。
        // ウィンドウを更新しておかないと OS によっては「応答なし」に見えるため、
        // フレームごとに黒で塗ってプレゼントしておく（第 9 章でここを実画面に差し替える）。
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);
        SDL_RenderPresent(ren);
    }

    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
