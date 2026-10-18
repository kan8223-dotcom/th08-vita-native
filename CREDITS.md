# Credits

## 原作

- 上海アリス幻樂団 / ZUN — 東方永夜抄 ～ Imperishable Night。原作データはこのプロジェクトに含まれません。

## エンジンと移植の系譜

- [GensokyoClub/th08](https://github.com/GensokyoClub/th08)（KSS、MIT）— 東方永夜抄の PC 再構築の原点。
- [N0zoM1z0/th08](https://github.com/N0zoM1z0/th08)（MIT）— Linux / portable64 対応。Win32 / Direct3D 8 の互換層（`src/modern/linux`）の元。
- [kan8223-dotcom/th08-psp-native](https://github.com/kan8223-dotcom/th08-psp-native) — 直接の元。ゲームロジック、原作データ分離、操作配置、文字描画。
- [kan8223-dotcom/th06-vita-native](https://github.com/kan8223-dotcom/th06-vita-native) / [th07-vita-native](https://github.com/kan8223-dotcom/th07-vita-native) — 起動時の確認画面、exe からのアイコン、gm.dls の音色セットを作るコード（vita/MidiBuild.cpp）。

## このプロジェクトのための部品（MIT, Copyright (c) 2026 kan82）

- `src/modern/vita/GxmRenderer.*` — touhou-modern-vita の GXM 描画から派生（[licenses/touhou-modern-vita/LICENSE](licenses/touhou-modern-vita/LICENSE)）。
- `third_party/touhou_dls_common` — DLS の読み込み、音色サブセット、整数合成器、ZUN の MIDI シーケンサ。Microsoft のプログラムや音色データは含みません。gm.dls は利用者が用意します。

## ライブラリ・ツール

- [VitaSDK](https://vitasdk.org/) — ツールチェーン、newlib、pthread-embedded、各ライブラリのパッケージ。
- [libvita2d](https://github.com/xerpi/libvita2d)（Sergi Granell / xerpi）— GXM の初期化とテクスチャ管理、起動時の文字表示。
- SDL2 / SDL2_ttf、FreeType、libpng、zlib、bzip2 — 詳細とライセンスは [THIRD_PARTY.md](THIRD_PARTY.md)。
- [stb_image](https://github.com/nothings/stb)（Sean Barrett、パブリックドメイン）— テクスチャの読み込み（`vita/include/stb_image.h`）。
- [open-shacccg](https://github.com/frangarcj/open-shacccg)（MIT）と Sony のシェーダーコンパイラ — 同梱シェーダー（.gxp）のコンパイルに使用（[SHADERS.md](src/modern/vita/shaders/SHADERS.md)）。どちらも実行ファイルにはリンクしていません。
- Noto Sans CJK JP（Adobe / Google、SIL OFL 1.1）— 同梱フォント。

## 謝辞

- 冴風（Saekaze、旧 Swiizyu）さん — 東方 Project の Switch ネイティブ移植（[saekaze/touhou-switch](https://github.com/saekaze/touhou-switch)）。この一連の移植のきっかけになりました。
- HENkaku / Ensō、VitaShell — Vita homebrew の基盤。
- 移植: kan82、OpenAI Codex、Anthropic Claude。

上記の原作者・上流・参照先は、この移植のサポート窓口ではありません。問い合わせはしないでください。
