#include <SDL2/SDL.h>

#include <cstdio>
#include <deque>
#include <sstream>
#include <string>

#include "nes/buttons.hpp"
#include "nes/system.hpp"

namespace {

uint8_t key_to_btn(SDL_Keycode k) {
    using namespace nes;
    switch (k) {
    case SDLK_z:
        return BTN_A;
    case SDLK_x:
        return BTN_B;
    case SDLK_RETURN:
        return BTN_START;
    case SDLK_RSHIFT:
        return BTN_SELECT;
    case SDLK_UP:
        return BTN_UP;
    case SDLK_DOWN:
        return BTN_DOWN;
    case SDLK_LEFT:
        return BTN_LEFT;
    case SDLK_RIGHT:
        return BTN_RIGHT;
    default:
        return 0;
    }
}

// ゲームパッドの現在の押下状態を NES のボタンビットにまとめる（未接続なら 0）
uint8_t poll_gamepad(SDL_GameController* gc) {
    using namespace nes;
    if (gc == nullptr) {
        return 0;
    }
    struct PadMap {
        SDL_GameControllerButton sdl;
        uint8_t nes;
    };
    static const PadMap kMap[] = {
        {SDL_CONTROLLER_BUTTON_B, BTN_A},  // 右ボタン（PS の ○）→ A。ファミコンは右が A
        {SDL_CONTROLLER_BUTTON_A, BTN_B},  // 下ボタン（PS の ×）→ B
        {SDL_CONTROLLER_BUTTON_BACK, BTN_SELECT},
        {SDL_CONTROLLER_BUTTON_START, BTN_START},
        {SDL_CONTROLLER_BUTTON_DPAD_UP, BTN_UP},
        {SDL_CONTROLLER_BUTTON_DPAD_DOWN, BTN_DOWN},
        {SDL_CONTROLLER_BUTTON_DPAD_LEFT, BTN_LEFT},
        {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, BTN_RIGHT},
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
        b |= BTN_LEFT;
    }
    if (lx > DEAD) {
        b |= BTN_RIGHT;
    }
    if (ly < -DEAD) {
        b |= BTN_UP;
    }
    if (ly > DEAD) {
        b |= BTN_DOWN;
    }
    return b;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: nes <rom>\n");
        return 1;
    }
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }

    constexpr int kScale = 3;  // 表示倍率（ガワの決めごと）
    SDL_Window* win = SDL_CreateWindow("NES", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, nes::System::kWidth * kScale, nes::System::kHeight * kScale, 0);
    SDL_Renderer* ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED);
    SDL_Texture* tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, nes::System::kWidth, nes::System::kHeight);

    SDL_AudioSpec want{}, got;
    want.freq = nes::System::kSampleRate;
    want.format = AUDIO_F32SYS;
    want.channels = 1;
    want.samples = 1024;
    SDL_AudioDeviceID dev = SDL_OpenAudioDevice(nullptr, 0, &want, &got, 0);
    SDL_PauseAudioDevice(dev, 0);

    nes::System sys(argv[1]);
    const std::string rom_path = argv[1];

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

    uint8_t btn = 0;
    bool running = true;
    bool turbo = false;

    // 実測 fps 表示（1 秒ごとにタイトルバーを更新。ペーシングの検証用）
    int fps_frames = 0;
    Uint32 fps_last = SDL_GetTicks();

    // パターンテーブルビューア（第 19 章）: F1 で別ウィンドウを開閉
    SDL_Window* dbg_win = nullptr;
    SDL_Renderer* dbg_ren = nullptr;
    SDL_Texture* dbg_tex = nullptr;
    static uint32_t dbg_buf[128 * 256];

    // 巻き戻し（第 19 章）: 毎フレームのステートをリングバッファに積む
    std::deque<std::string> rewind_buf;
    constexpr size_t kRewindMax = 300;  // 約 5 秒ぶん（1 ステート ≈ 260KB × 300 ≈ 80MB）

    // イベント処理: 終了要求・キー入力・ゲームパッドの抜き差し。
    // メインループとは仕事が違うのでラムダに隔離する（第 19 章のホットキーもここへ）
    auto handle_events = [&]() {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) {
                running = false;
            }
            if (ev.type == SDL_KEYDOWN || ev.type == SDL_KEYUP) {
                if (ev.key.keysym.sym == SDLK_ESCAPE) {
                    running = false;
                }
                if (ev.key.keysym.sym == SDLK_TAB) {
                    turbo = (ev.type == SDL_KEYDOWN);  // 押している間だけターボ
                }
                if (ev.key.keysym.sym == SDLK_F1 && ev.type == SDL_KEYDOWN) {
                    if (dbg_win == nullptr) {  // 開く
                        dbg_win = SDL_CreateWindow("CHR", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                                   128 * 2, 256 * 2, 0);
                        dbg_ren = SDL_CreateRenderer(dbg_win, -1, SDL_RENDERER_ACCELERATED);
                        dbg_tex = SDL_CreateTexture(dbg_ren, SDL_PIXELFORMAT_ARGB8888,
                                                    SDL_TEXTUREACCESS_STREAMING, 128, 256);
                    } else {  // 閉じる
                        SDL_DestroyTexture(dbg_tex);
                        SDL_DestroyRenderer(dbg_ren);
                        SDL_DestroyWindow(dbg_win);
                        dbg_win = nullptr;
                        dbg_ren = nullptr;
                        dbg_tex = nullptr;
                    }
                }
                if (ev.key.keysym.sym == SDLK_F5 && ev.type == SDL_KEYDOWN) {
                    sys.save_state(rom_path + ".st1");  // いまの状態を丸ごと保存
                }
                if (ev.key.keysym.sym == SDLK_F8 && ev.type == SDL_KEYDOWN) {
                    sys.load_state(rom_path + ".st1");  // 保存した瞬間に巻き戻す
                }
                if (ev.key.keysym.sym == SDLK_F9 && ev.type == SDL_KEYDOWN) {
                    sys.reset();
                }
                uint8_t b = key_to_btn(ev.key.keysym.sym);
                if (ev.type == SDL_KEYDOWN) {
                    btn |= b;
                } else {
                    btn &= ~b;
                }
            }
            if (ev.type == SDL_CONTROLLERDEVICEADDED && gc == nullptr) {
                gc = SDL_GameControllerOpen(ev.cdevice.which);
            }
            if (ev.type == SDL_CONTROLLERDEVICEREMOVED && gc != nullptr && !SDL_GameControllerGetAttached(gc)) {
                SDL_GameControllerClose(gc);
                gc = nullptr;
            }
        }
    };

    while (running) {
        handle_events();
        sys.set_pad1(btn | poll_gamepad(gc));

        // R を押している間は巻き戻し（リングバッファから 1 フレームずつ逆再生）
        const Uint8* keys = SDL_GetKeyboardState(nullptr);
        if (keys[SDL_SCANCODE_R] && !rewind_buf.empty()) {
            std::istringstream ss(rewind_buf.back());
            rewind_buf.pop_back();
            sys.load_state_from(ss);  // fb_ も復元されるので描画はこのままでよい
        } else {
            sys.run_frame();
            std::ostringstream ss;
            sys.save_state_to(ss);
            rewind_buf.push_back(ss.str());
            if (rewind_buf.size() > kRewindMax) {
                rewind_buf.pop_front();
            }
        }

        SDL_UpdateTexture(tex, nullptr, sys.framebuffer(), nes::System::kWidth * 4);  // 1 行 = 256px × 4byte（第 9 章参照）
        SDL_RenderClear(ren);
        SDL_RenderCopy(ren, tex, nullptr, nullptr);
        SDL_RenderPresent(ren);

        if (dbg_win != nullptr) {  // パターンテーブルを毎フレーム描き直す（CHR-RAM の書き換えも見える）
            sys.debug_pattern_table(dbg_buf);
            SDL_UpdateTexture(dbg_tex, nullptr, dbg_buf, 128 * 4);
            SDL_RenderClear(dbg_ren);
            SDL_RenderCopy(dbg_ren, dbg_tex, nullptr, nullptr);
            SDL_RenderPresent(dbg_ren);
        }

        auto& a = sys.take_audio();
        if (!turbo) {
            SDL_QueueAudio(dev, a.data(), static_cast<Uint32>(a.size() * sizeof(float)));
        }
        a.clear();
        if (!turbo) {
            while (SDL_GetQueuedAudioSize(dev) > 12000) {
                SDL_Delay(1);
            }
        }

        fps_frames++;
        Uint32 now = SDL_GetTicks();
        if (now - fps_last >= 1000) {
            char title[32];
            std::snprintf(title, sizeof(title), "NES  %.1f fps", fps_frames * 1000.0 / (now - fps_last));
            SDL_SetWindowTitle(win, title);
            fps_frames = 0;
            fps_last = now;
        }
    }

    sys.save_sram();
    if (dbg_win != nullptr) {
        SDL_DestroyTexture(dbg_tex);
        SDL_DestroyRenderer(dbg_ren);
        SDL_DestroyWindow(dbg_win);
    }
    if (gc != nullptr) {
        SDL_GameControllerClose(gc);
    }
    SDL_CloseAudioDevice(dev);
    SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
