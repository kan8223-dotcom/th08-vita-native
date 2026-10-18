# 東方永夜抄 PS Vita ネイティブ移植（th08-vita-native）

> This port is based on an AI-generated decompilation of TH08 that is not affiliated with or endorsed by Gensokyo Club. Gensokyo Club does not provide support for this project. For the community-maintained decompilation, refer to the official Gensokyo Club repositories.

**お知らせ:** この移植は現在、Gensokyo Club の th08 のスナップショットを元にした [N0zoM1z0/th08](https://github.com/N0zoM1z0/th08) をデコンパイルとして使っています。Gensokyo Club による東方永夜抄の公式デコンパイルが公開されたら、そちらを元にした移植へ切り替えます。

PS Vita で東方永夜抄を遊ぶための非公式の移植です。
PSP 版（[th08-psp-native](https://github.com/kan8223-dotcom/th08-psp-native)）と同じゲームロジックを、Vita の GPU（GXM）で直接描いています。

**原作のデータは入っていません。** 遊ぶには、ご自身で持っている原作（Windows 版 東方永夜抄 1.00d）のファイルが必要です。

English: [README_EN.md](README_EN.md)

## 特徴

- **追加のランタイム不要。** OpenGL ES などの互換層を使わず、GXM を直接使っています。シェーダーはあらかじめコンパイルして実行ファイルに埋め込んであるので、本体側に追加で入れるものはありません。
- **置くだけで起動。** 原作のフォルダの中身を決まった場所にコピーするだけです。名前の変更や変換はいりません。
- **フォント同梱。** Noto Sans JP（SIL OFL 1.1）を入れてあるので、フォントを用意しなくても遊べます。原作と同じ MS ゴシックにしたい場合だけ、任意で置けます。
- **MIDI（任意）。** Windows の gm.dls を置くと、原作の MIDI モードを Microsoft GS Wavetable Synth（MSGS）の音色で鳴らせます。MSGS の同時発音数（32＋8）では主旋律が切れる場面があるため、96 声で鳴らしています。
- **画面の切り替え。** 640×480 の画面を 960×544 に引き伸ばして表示します。SELECT ボタン、またはオプションの画面モードで、4:3 表示とすぐに切り替えられます（再起動なし）。

## 必要なもの

- CFW（HENkaku / Ensō など）の入った PS Vita と VitaShell
- 原作: 東方永夜抄 1.00d（Windows 版）

## 導入

1. `th08-vita-native.vpk` を VitaShell でインストールします。
2. 原作のフォルダの中身を、`ux0:data/th08/` にそのままコピーします。

   | 必要なもの | |
   |---|---|
   | `th08.dat` | 必須 |
   | `thbgm.dat` | 必須（BGM） |
   | `th08.exe` | 任意（アイコン用） |

3. 起動します。足りないファイルがあれば、その名前を画面に表示します（START で終了）。

`th08.exe` を置いておくと、初回起動時にその exe からアイコン（32×32 を 4 倍、ぼかしなし）を取り出して、LiveArea のアイコンに書き込みます。exe はこのためだけに読みます。無くても遊べます（同梱の汎用アイコンのままになります）。

設定・スコア・リプレイは `ux0:data/th08/` に保存されます。

### 任意: MS ゴシック

Windows の `C:\Windows\Fonts\msgothic.ttc` を `ux0:data/th08/` にコピーすると、次の起動から原作と同じ字になります。無いとき、または読めないときは同梱の Noto Sans JP を使います。

### 任意: MIDI（MSGS の音色）

1. Windows の `C:\Windows\System32\drivers\gm.dls` を `ux0:data/th08/` にコピーします。
2. ゲームのオプションで BGM を「MIDI」にします。

gm.dls を置いた後の最初の起動で、永夜抄の曲で使う音色だけを gm.dls から取り出して `ux0:data/th08/midi-th08.tdsb` を作ります（画面に進み具合を表示します）。2 回目からはこれを読みます。gm.dls が無いときに MIDI を選ぶと、WAV で鳴ります。

`msgothic.ttc`・`gm.dls` と、そこから作られたファイル（`midi-th08.tdsb`）は個人用です。再配布しないでください。

## 操作（PSP 版と同じ）

| ボタン | 動作 |
|---|---|
| 方向キー / 左スティック | 移動 |
| × | ショット / 決定 |
| ○ | ボム / キャンセル |
| □ / L / R | 低速移動 |
| △ | 会話を飛ばす |
| START | ポーズ / メニュー |
| SELECT | 画面の切り替え（全画面 / 4:3） |

## 実機での速さ

PS Vita（CPU 333 MHz / GPU 222 MHz。ゲームが起動時にこのクロックを設定します）、Normal での面ごとの平均 fps です（上限は 60）。1〜6A は通しプレイ、Extra は Extra のみを通しで、BGM は MIDI。

| 面 | 平均 fps |
|---|---|
| 1 | 59.9 |
| 2 | 59.8 |
| 3 | 59.5 |
| 4B | 59.6 |
| 5 | 59.1 |
| 6A | 59.3 |
| Extra | 58.9 |

（2026-10-18〜19 測定）

## ビルド

[VitaSDK](https://vitasdk.org/)（SDL2・SDL2_ttf・libvita2d・FreeType・libpng・bzip2・zlib を含む標準のパッケージ一式）と Python 3 が必要です。

```sh
export VITASDK=/path/to/vitasdk
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=$VITASDK/share/vita.toolchain.cmake
cmake --build build
```

`build/th08-vita-native.vpk` ができます。シェーダーはコンパイル済み（.gxp）を実行ファイルに埋め込みます。ソース（.cg）も同じ場所にあります（[SHADERS.md](src/modern/vita/shaders/SHADERS.md)）。

## クレジットとライセンス

- 本体: **MIT**（[LICENSE](LICENSE)。Copyright (c) 2025 KSS、Copyright (c) 2026 N0zoM1z0 の表示を保持）。
- PC 再構築の原点: [GensokyoClub/th08](https://github.com/GensokyoClub/th08)（KSS、MIT）。
- 直接の移植元: [N0zoM1z0/th08](https://github.com/N0zoM1z0/th08)（Linux / portable64 対応、MIT）。両者の著作権表示を保持しています。
- 経路: GensokyoClub/th08 → N0zoM1z0/th08 → [kan8223-dotcom/th08-psp-native](https://github.com/kan8223-dotcom/th08-psp-native) → この Vita 版。
- `src/modern/vita/GxmRenderer.*`（GXM 描画。touhou-modern-vita から派生）と `third_party/touhou_dls_common`（gm.dls の MIDI 合成器）: MIT。touhou_dls_common は Microsoft のコードを含みません。利用者の gm.dls を読んで鳴らします。
- 同梱フォント Noto Sans JP: SIL Open Font License 1.1（[licenses/NotoSansJP/](licenses/NotoSansJP/)）。
- 画像の読み込み: stb_image（パブリックドメイン）。
- 冴風（Saekaze、旧 Swiizyu）さん — Switch ネイティブ移植（[saekaze/touhou-switch](https://github.com/saekaze/touhou-switch)）。この一連の移植のきっかけになりました。
- 静的リンクしているライブラリとそのライセンス: [THIRD_PARTY.md](THIRD_PARTY.md)。詳しいクレジット: [CREDITS.md](CREDITS.md)。
- 移植: kan82、OpenAI Codex、Anthropic Claude。

This software uses the FreeType Project font engine.

## 免責

- 東方永夜抄の著作権は上海アリス幻樂団にあります。この移植は非公式のもので、上海アリス幻樂団とは関係ありません。
- 原作のデータ・exe・音楽、MS ゴシック、gm.dls はこのリポジトリにも VPK にも含まれていません。
- 無保証です。上記の原作者・上流のプロジェクトへ、この移植についての問い合わせはしないでください。
