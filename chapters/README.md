# 章ごとの完成コード

各 `chXX_*/` ディレクトリは、**書籍本文をその章まで忠実に写経した結果**のスナップショットです（CMakeLists.txt も含みます）。それぞれ独立してビルドできます。

```sh
cd chapters/ch05_cpu_instructions
cmake -S . -B build      # macOS (Homebrew) では -DCMAKE_PREFIX_PATH=/opt/homebrew を追加
cmake --build build
./build/nes path/to/rom.nes
```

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

注意: PPU の描画パイプラインは章ごとに段階的です。ch08 は骨組み（描画なし）、
ch09 は背景の簡易描画、ch10 は + スプライト簡易描画、ch11 以降は
走査線精度の完成版（loopy）です。詳細は書籍本文の第 8〜11 章を参照してください。
