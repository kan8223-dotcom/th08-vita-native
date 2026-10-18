#pragma once
// Per-frame hook of the engine loop: src/main.cpp calls th08_headless_frame()
// once per simulated tick (implemented in headless.cpp).
#ifdef __cplusplus
extern "C" {
#endif
unsigned long long th08_headless_clock_us(void);
void th08_headless_frame(unsigned long long calcUs, unsigned long long drawUs);
int th08_headless_exit_requested(void);
void th08_headless_shutdown(void);
void th08_headless_loader_mark(const char *tag);
#ifdef __cplusplus
}
#endif
