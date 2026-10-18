#pragma once
// TH08 Vita build: no-op fallbacks for PSP-only trace macros that the
// game sources use outside their PSP guards.  Forced-included before every
// translation unit; a source's own definition (PSP builds) is never reached here.
#ifndef TH08_PSP_CHAIN_TRACE
#define TH08_PSP_CHAIN_TRACE(kind, prio) do { } while (0)
#endif
#ifndef TH08_PSP_RNG_TRACE
#define TH08_PSP_RNG_TRACE(tag) do { } while (0)
#endif
#ifndef TH08_PSP_ANM_RAND_TRACE
#define TH08_PSP_ANM_RAND_TRACE(op) do { } while (0)
#endif
// psp/enemy_active_bitmap_audit.hpp is included only under PSP guards; its own
// non-audit branch is the same no-op set.
#ifndef TH08_PSP_ENEMY_BITMAP_RESET
#define TH08_PSP_ENEMY_BITMAP_RESET(manager) ((void)0)
#define TH08_PSP_ENEMY_BITMAP_TEARDOWN(manager) ((void)0)
#define TH08_PSP_ENEMY_BITMAP_TRACK(manager, index) ((void)0)
#define TH08_PSP_ENEMY_BITMAP_UNTRACK(manager, index) ((void)0)
#define TH08_PSP_ENEMY_BITMAP_SYNC(manager, enemy) ((void)0)
#define TH08_PSP_ENEMY_BITMAP_BEGIN_FRAME(manager) ((void)0)
#define TH08_PSP_ENEMY_BITMAP_OBSERVE(manager, index, active) ((void)0)
#define TH08_PSP_ENEMY_BITMAP_END_FRAME(manager) ((void)0)
#endif
