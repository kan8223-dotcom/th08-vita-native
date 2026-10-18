# Touhou 8 (IN) native PS Vita port (th08-vita-native)

> This port is based on an AI-generated decompilation of TH08 that is not affiliated with or endorsed by Gensokyo Club. Gensokyo Club does not provide support for this project. For the community-maintained decompilation, refer to the official Gensokyo Club repositories.

**Notice:** This port currently uses [N0zoM1z0/th08](https://github.com/N0zoM1z0/th08), based on a snapshot of Gensokyo Club's th08, as its decompilation. Once Gensokyo Club releases its official TH08 decompilation, the port will switch its base to it.

An unofficial port of Touhou Eiyashou ~ Imperishable Night to the PS Vita.
It runs the same game logic as the PSP port ([th08-psp-native](https://github.com/kan8223-dotcom/th08-psp-native)) and draws with the Vita GPU (GXM) directly.

**No original game data is included.** You need your own copy of the Windows game (version 1.00d).

## Features

- No extra runtime: GXM is used directly (no OpenGL ES layer); the shaders are precompiled and embedded in the executable.
- Copy the game folder and play: no renaming or conversion.
- Noto Sans JP (SIL OFL 1.1) is bundled; MS Gothic is optional.
- Optional MIDI: with Windows' gm.dls the MIDI mode plays with the Microsoft GS Wavetable Synth instruments (96 voices, so the lead is not cut where MSGS's 32+8 voices run out).
- 640x480 stretched to 960x544; SELECT or the screen mode in the options switches to 4:3 at once.

## Install

1. Install `th08-vita-native.vpk` with VitaShell (HENkaku / Ensō).
2. Copy the contents of your game folder to `ux0:data/th08/`:
   `th08.dat` and `thbgm.dat` (required), and `th08.exe`
   (optional: on first start its icon is written to the LiveArea icon).
3. Start the game. Missing files are listed on screen (START exits).

Settings, scores and replays are saved in `ux0:data/th08/`.

Optional: copy `C:\Windows\Fonts\msgothic.ttc` to `ux0:data/th08/` for the original font (if it is missing or cannot be read, the bundled Noto Sans JP is used).
Optional: copy `C:\Windows\System32\drivers\gm.dls` to `ux0:data/th08/` and choose MIDI in the options.
The first start after that builds `midi-th08.tdsb` (the instruments the songs use) with a progress screen.
Without gm.dls, the MIDI setting plays the WAV soundtrack.
These files and anything made from them are for personal use only; do not redistribute them.

## Controls (same as the PSP port)

D-pad / left stick: move. Cross: shot / OK. Circle: bomb / cancel. Square / L / R: focus. Triangle: skip dialogue. START: pause / menu. SELECT: full screen / 4:3.

## Performance

PS Vita at CPU 333 MHz / GPU 222 MHz (set by the game), Normal: average fps per stage (60 at most). Stages 1-6A in one run, Extra on its own, MIDI music (2026-10-18 to 19).

| Stage | Average fps |
|---|---|
| 1 | 59.9 |
| 2 | 59.8 |
| 3 | 59.5 |
| 4B | 59.6 |
| 5 | 59.1 |
| 6A | 59.3 |
| Extra | 58.9 |

## Build

Requires [VitaSDK](https://vitasdk.org/) with its standard packages (SDL2, SDL2_ttf, libvita2d, FreeType, libpng, bzip2, zlib) and Python 3.

```sh
export VITASDK=/path/to/vitasdk
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=$VITASDK/share/vita.toolchain.cmake
cmake --build build
```

This makes `build/th08-vita-native.vpk`. The compiled shaders (.gxp) and their sources (.cg) are in `src/modern/vita/shaders/` ([SHADERS.md](src/modern/vita/shaders/SHADERS.md)).

## Credits and licenses

- The port: MIT ([LICENSE](LICENSE); Copyright (c) 2025 KSS, Copyright (c) 2026 N0zoM1z0 kept).
  Lineage: [GensokyoClub/th08](https://github.com/GensokyoClub/th08) → [N0zoM1z0/th08](https://github.com/N0zoM1z0/th08) → [kan8223-dotcom/th08-psp-native](https://github.com/kan8223-dotcom/th08-psp-native) → this port.
- `src/modern/vita/GxmRenderer.*` (derived from touhou-modern-vita) and `third_party/touhou_dls_common`: MIT.
  touhou_dls_common contains no Microsoft code; it reads the user's gm.dls.
- Noto Sans JP: SIL Open Font License 1.1 ([licenses/NotoSansJP/](licenses/NotoSansJP/)). stb_image: public domain.
- Saekaze (formerly Swiizyu) — native Switch ports ([saekaze/touhou-switch](https://github.com/saekaze/touhou-switch)); the spark that started this series of ports.
- Statically linked libraries: [THIRD_PARTY.md](THIRD_PARTY.md). Credits: [CREDITS.md](CREDITS.md).
- Port: kan82, OpenAI Codex, Anthropic Claude.

This software uses the FreeType Project font engine.

Touhou Eiyashou is © Team Shanghai Alice. This port is unofficial and not affiliated with Team Shanghai Alice.
The original data, executable and music, MS Gothic and gm.dls are not included in this repository or the VPK.
No warranty. Please do not contact the original authors or the upstream projects about this port.
