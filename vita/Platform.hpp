#pragma once
// Runtime log ux0:data/th08/vita-runtime.log, started fresh at every launch.
// Written only before the game starts and when it exits (start-up checks,
// icon, MIDI preparation), never during play.
void th08_vita_log_begin();
void th08_vita_log(const char *format, ...) __attribute__((format(printf, 1, 2)));
// Boot steps before the game starts (vita/Startup.cpp).
void th08_vita_startup();
// Font for the game's text: msgothic.ttc from the data directory when it
// opens, otherwise the bundled Noto Sans JP.
const char *th08_vita_font_path();
