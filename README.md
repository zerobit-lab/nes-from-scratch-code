# nes-from-scratch-code

書籍 **『ゼロからの NES エミュレータ自作入門 — C++ と SDL2 で作る 6502 / PPU / APU』**（Kindle）のサンプルコード集です。

各 `chapters/chXX_*/` は、**書籍本文を第 XX 章まで忠実に写経した結果**の完成形スナップショットです（CMakeLists.txt を含み、それぞれ単独でビルドできます）。写経していて動かなくなったときの照合にも使ってください。

## ビルド方法

必要環境: C++17 コンパイラ / CMake 3.20+ / SDL2

```sh
cd chapters/ch05_cpu_instructions
cmake -S . -B build      # macOS (Homebrew) では -DCMAKE_PREFIX_PATH=/opt/homebrew を追加
cmake --build build
./build/nes path/to/rom.nes
```

## 章一覧

| 章 | ディレクトリ | 内容 |
|----|----|----|
| 01 | ch01_setup | SDL2 ウィンドウのみ |
| 02 | ch02_ines_rom | iNES ローダ (CLI ダンプ) |
| 03 | ch03_bus_memory | Bus + 2KB RAM |
| 04 | ch04_cpu_basics | CPU + Bus + NROM |
| 05 | ch05_cpu_instructions | 全命令 |
| 06 | ch06_cpu_test | + nestest_runner |
| 07 | ch07_cpu_interrupts | NMI/IRQ |
| 08 | ch08_ppu_basics | PPU レジスタ + ウィンドウ表示（骨組み、描画なし） |
| 09 | ch09_ppu_background | 背景描画（フレーム末まとめ描画の簡易版） |
| 10 | ch10_ppu_sprites | + スプライト（簡易版） |
| 11 | ch11_ppu_scroll | 走査線精度の完成版（loopy + スクロール + sprite 0 hit） |
| 12 | ch12_input | コントローラ |
| 13 | ch13_mappers | NROM |
| 14 | ch14_advanced_mappers | + MMC1/UxROM/CNROM/MMC3 |
| 15 | ch15_apu_basics | APU 骨組み |
| 16 | ch16_apu_channels | 各チャネル |
| 17 | ch17_apu_mixer | 非線形ミキサ |
| 18 | ch18_sdl_frontend | フル SDL フロントエンド |
| 19 | ch19_save_state | セーブステート |
| 20 | ch20_super_mario | 最終形 |

PPU の描画パイプラインは章ごとに段階的です（ch08 = 骨組み → ch09 = 背景簡易 → ch10 = + スプライト簡易 → ch11+ = 走査線精度）。詳細は書籍本文の第 8〜11 章を参照してください。

## 更新履歴

- **2026-12**：書籍の誤りの修正に合わせて、第11〜20章のコードを直しました。写し終えたコードと違う場合は、この版のコードに合わせてください。
  - MMC3（Mapper 4）のゲームが起動しない誤り（第14〜20章の `src/mapper_mmc3.cpp`）
  - MMC3 の IRQ で画面を分ける位置がずれる誤り（第14〜20章の `src/ppu.cpp`、`src/ppu_bus.cpp`、`include/nes/ppu_bus.hpp`、`src/mapper_mmc3.cpp`。第13章以降の `clear_irq()` は不要になったので削除）
  - ROM の大きさを超えたバンク番号で、範囲の外を読む誤り（第14〜20章の `src/mapper_mmc1.cpp`、`src/mapper_cnrom.cpp`、`src/mapper_mmc3.cpp`）
  - ゲームパッドの A と B の割り当て、音の待ち行列、DMC の雑音の修正（書籍の 2026-07 の本文に合わせたもの）

## ROM について

このリポジトリに ROM ファイルは含まれません。動作確認には次を使います（詳細は書籍本文で案内しています）:

- `nestest.nes` — CPU テスト ROM（合法・無料配布）
- [Alter Ego](https://shiru.untergrund.net/files/nes/alter_ego.zip) / [Lan Master](https://shiru.untergrund.net/files/nes/lan_master.zip) — Shiru 作のフリーホームブリュー
- [nes-test-roms](https://github.com/christopherpow/nes-test-roms) — テスト ROM 集

## ライセンス

- 本リポジトリのソースコード: [MIT License](LICENSE)
- 書籍本文（文章・図版）の著作権は著者に帰属します（本リポジトリには含まれません）
