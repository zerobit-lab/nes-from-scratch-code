#include <SDL2/SDL.h>
#include <cstdio>
#include <fstream>
#include <string>

#include "nes/apu.hpp"
#include "nes/bus.hpp"
#include "nes/buttons.hpp"
#include "nes/cartridge.hpp"
#include "nes/controller.hpp"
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

    // バッテリーバックアップ: 起動時に <rom>.sav があれば SRAM へ読み込む（14.7）
    const std::string sav_path = std::string(argv[1]) + ".sav";
    if (cart.has_battery && !cart.sram.empty()) {
        std::ifstream f(sav_path, std::ios::binary);
        if (f) {
            f.read(reinterpret_cast<char*>(cart.sram.data()),
                   static_cast<std::streamsize>(cart.sram.size()));
        }
    }

    nes::Bus bus(*mapper);

    nes::Cpu cpu(bus);
    cpu.reset();

    nes::Apu apu(bus);

    nes::Ppu ppu(*mapper);
    bus.attach_ppu(&ppu);
    bus.attach_cpu(&cpu);  // OAM DMA で cpu_->add_stall() を呼ぶため必須（8.11 参照）
    bus.attach_apu(&apu);
    ppu.attach_cpu(&cpu);  // VBlank で NMI を CPU に送るため必須

    nes::Controller pad1;
    bus.attach_pads(&pad1, nullptr);  // 1P のみ。2P は nullptr

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }

    SDL_Window* win =
        SDL_CreateWindow("NES", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                         kNesWidth * kScale, kNesHeight * kScale, 0);
    SDL_Renderer* ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED);
    SDL_Texture* tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888,
                                         SDL_TEXTUREACCESS_STREAMING, 256, 240);

    SDL_AudioSpec want{}, got{};
    want.freq = nes::Apu::kSampleRate;
    want.format = AUDIO_F32SYS;
    want.channels = 1;
    want.samples = 1024;
    SDL_AudioDeviceID dev = SDL_OpenAudioDevice(nullptr, 0, &want, &got, 0);
    SDL_PauseAudioDevice(dev, 0);

    // 接続済みゲームパッドを 1 つ開く（無ければ後でホットプラグで拾う）
    SDL_GameController* gc = nullptr;
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
        if (SDL_IsGameController(i)) {
            gc = SDL_GameControllerOpen(i);
            if (gc != nullptr) {
                break;
            }
        }
    }

    uint8_t pad_state = 0;  // 現在押されているボタンのビット集合
    auto key_to_btn = [](SDL_Keycode k) -> uint8_t {
        switch (k) {
        case SDLK_z:
            return nes::BTN_A;
        case SDLK_x:
            return nes::BTN_B;
        case SDLK_RSHIFT:
            return nes::BTN_SELECT;
        case SDLK_RETURN:
            return nes::BTN_START;
        case SDLK_UP:
            return nes::BTN_UP;
        case SDLK_DOWN:
            return nes::BTN_DOWN;
        case SDLK_LEFT:
            return nes::BTN_LEFT;
        case SDLK_RIGHT:
            return nes::BTN_RIGHT;
        }
        return 0;
    };

    // ゲームパッドの現在の押下状態を NES のボタンビットにまとめる（未接続なら 0）
    auto poll_gamepad = [](SDL_GameController* gc) -> uint8_t {
        if (gc == nullptr) {
            return 0;
        }
        struct PadMap {
            SDL_GameControllerButton sdl;
            uint8_t nes;
        };
        static const PadMap kMap[] = {
            {SDL_CONTROLLER_BUTTON_B, nes::BTN_A},  // 右ボタン（PS の ○）→ A。ファミコンは右が A
            {SDL_CONTROLLER_BUTTON_A, nes::BTN_B},  // 下ボタン（PS の ×）→ B
            {SDL_CONTROLLER_BUTTON_BACK, nes::BTN_SELECT},
            {SDL_CONTROLLER_BUTTON_START, nes::BTN_START},
            {SDL_CONTROLLER_BUTTON_DPAD_UP, nes::BTN_UP},
            {SDL_CONTROLLER_BUTTON_DPAD_DOWN, nes::BTN_DOWN},
            {SDL_CONTROLLER_BUTTON_DPAD_LEFT, nes::BTN_LEFT},
            {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, nes::BTN_RIGHT},
        };
        uint8_t b = 0;
        for (const auto& m : kMap) {
            if (SDL_GameControllerGetButton(gc, m.sdl)) {
                b |= m.nes;
            }
        }
        // 左スティックも十字キーとして扱う（デッドゾーン 8000）
        constexpr int DEAD = 8000;
        int lx = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTX);
        int ly = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTY);
        if (lx < -DEAD) {
            b |= nes::BTN_LEFT;
        }
        if (lx > DEAD) {
            b |= nes::BTN_RIGHT;
        }
        if (ly < -DEAD) {
            b |= nes::BTN_UP;
        }
        if (ly > DEAD) {
            b |= nes::BTN_DOWN;
        }
        return b;
    };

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
            if (ev.type == SDL_KEYDOWN) {
                pad_state |= key_to_btn(ev.key.keysym.sym);
            }
            if (ev.type == SDL_KEYUP) {
                pad_state &= ~key_to_btn(ev.key.keysym.sym);
            }
            if (ev.type == SDL_CONTROLLERDEVICEADDED && gc == nullptr) {
                gc = SDL_GameControllerOpen(ev.cdevice.which);
            }
            if (ev.type == SDL_CONTROLLERDEVICEREMOVED && gc != nullptr && !SDL_GameControllerGetAttached(gc)) {
                SDL_GameControllerClose(gc);
                gc = nullptr;
            }
        }
        pad1.set_state(pad_state | poll_gamepad(gc));  // キーボード OR ゲームパッド

        // 1 frame 進める
        while (true) {
            int c = cpu.step();
            for (int i = 0; i < c * 3; ++i) {
                ppu.step();
            }
            for (int i = 0; i < c; ++i) {
                apu.step_cpu_cycle();
            }
            if (apu.irq_pending()) {
                cpu.trigger_irq();
            }
            if (mapper->irq_pending()) {
                cpu.trigger_irq();
            }
            if (ppu.frame_ready()) {
                break;
            }
        }

        auto& buf = apu.take_samples();
        SDL_QueueAudio(dev, buf.data(), static_cast<Uint32>(buf.size() * sizeof(float)));
        buf.clear();
        // オーディオ同期: キューが溜まりすぎたら待つ（音切れ・加速の防止）
        while (SDL_GetQueuedAudioSize(dev) > 12000) {
            SDL_Delay(1);
        }

        SDL_UpdateTexture(tex, nullptr, ppu.framebuffer(), 256 * 4);  // 1 行 = 256px × 4byte
        SDL_RenderClear(ren);
        SDL_RenderCopy(ren, tex, nullptr, nullptr);
        SDL_RenderPresent(ren);
    }

    // バッテリーバックアップ: 終了時に SRAM を <rom>.sav へ書き出す（14.7）
    if (cart.has_battery && !cart.sram.empty()) {
        std::ofstream f(sav_path, std::ios::binary);
        f.write(reinterpret_cast<const char*>(cart.sram.data()),
                static_cast<std::streamsize>(cart.sram.size()));
    }

    SDL_CloseAudioDevice(dev);
    if (gc != nullptr) {
        SDL_GameControllerClose(gc);
    }
    SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
