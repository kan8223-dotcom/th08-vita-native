// TH08 Vita: the engine's per-frame hook (src/main.cpp calls it once per
// simulated tick) and the display toggle.  The game logic never reads
// anything set here.
#define _WIN32_WINNT 0x0500
#include "th_pch.h"

#include "GameManager.hpp"
#include "Global.hpp"
#include "Supervisor.hpp"
#include "modern/headless/headless.hpp"

#include <cstring>
#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>

extern "C" unsigned long long th08_headless_clock_us(void)
{
    return static_cast<unsigned long long>(sceKernelGetProcessTimeWide());
}

// Frames run so far; vita/main.cpp keeps the system awake while it moves.
extern "C" volatile unsigned long g_th08HeadlessTicks;
volatile unsigned long g_th08HeadlessTicks;

// Display scaling for the Vita present: the option menu's MODE (cfg.windowed,
// 0 = FullScreen stretched to 960x544, 1 = Window at 4:3), also toggled by
// SELECT at any time.  Display only; the simulation never reads it.
extern "C" int th08_vita_display_windowed(void)
{
    return th08::g_Supervisor.cfg.windowed != 0;
}

namespace
{
void VitaSelectTogglesDisplay()
{
    static bool wasDown;
    SceCtrlData pad;
    memset(&pad, 0, sizeof(pad));
    if (sceCtrlPeekBufferPositive(0, &pad, 1) <= 0) return;
    const bool down = (pad.buttons & SCE_CTRL_SELECT) != 0;
    if (down && !wasDown) th08::g_Supervisor.cfg.windowed = th08::g_Supervisor.cfg.windowed ? 0 : 1;
    wasDown = down;
}
} // namespace

extern "C" void th08_headless_frame(unsigned long long, unsigned long long)
{
    using namespace th08;
    VitaSelectTogglesDisplay();
    ++g_th08HeadlessTicks;
    // Stage setup runs on a worker thread while the main thread polls
    // gameplaySetupState every tick: yield briefly during that wait so the
    // worker gets the core.  This cannot alter the simulation.
    if (g_GameManager.gameplaySetupState != 0 || g_Supervisor.subthreadActive)
        sceKernelDelayThread(200);
}

extern "C" void th08_headless_loader_mark(const char *) {}

extern "C" int th08_headless_exit_requested(void)
{
    return 0;
}

extern "C" void th08_headless_shutdown(void) {}

// Out-of-line copies for the link.  AsciiManager.cpp defines
// AnmVmBase::Initialize() as `inline` in one translation unit only (the
// original 0x4068e0 body); the render audit is not compiled here.
#include "ZunResult.hpp"
#include "AnmManager.hpp"
namespace th08
{
void AnmVmBase::Initialize()
{
    memset(this, 0, sizeof(AnmVmBase));

    this->scale.x = 1.0f;
    this->scale.y = 1.0f;
    this->color1.d3dColor = COLOR_WHITE;
    D3DXMatrixIdentity(&this->matrix1);
    this->flags = 7;
    this->currentTimeInScript.Initialize();
}
namespace modern
{
bool IsEnemyRenderAuditEnabled() { return false; }
ZunResult AuditEnemyPrimaryDraw(Enemy *) { return ZUN_SUCCESS; }
} // namespace modern
} // namespace th08
