// TH08 native Vita entry: start-up checks (vita/Startup.cpp), then the game
// with its data in ux0:data/th08, drawn through src/modern/vita/d3d8_gxm.cpp.
#include "Platform.hpp"

#include <psp2/ctrl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>

#include <cstdio>
#include <cstdlib>

static_assert(sizeof(void *) == 4 && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__, "Native Vita ARM32 LE");

extern "C" {
unsigned int sceUserMainThreadStackSize = 4u * 1024u * 1024u;
unsigned int _newlib_heap_size_user = 128u * 1024u * 1024u; // leaves room for GXM memblocks
}
int th08_headless_runtime_main(int argc, char **argv);
extern "C" void th08_headless_shutdown(void);
extern "C" volatile unsigned long g_th08HeadlessTicks;
extern "C" volatile unsigned long g_th08VitaPresents;

static const char kDataDirectory[] = "ux0:data/th08";

// Called by the renderer after every present; nothing to do here.
extern "C" void th08_vita_frame_presented(unsigned long) {}

// Holds off the system's idle timer while the game runs: without it the Vita
// blanks the screen and suspends the whole process when no button is pressed.
static int PowerTickThread(SceSize, void *)
{
    unsigned long lastPresents = 0, lastTicks = 0;
    for (;;)
    {
        sceKernelDelayThread(1000 * 1000);
        const unsigned long presents = g_th08VitaPresents, ticks = g_th08HeadlessTicks;
        if (ticks != lastTicks || presents != lastPresents)
            sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT);
        lastPresents = presents;
        lastTicks = ticks;
    }
    return 0;
}

int main(int, char **)
{
    // The clocks of the TH06/TH07 Vita ports.
    scePowerSetArmClockFrequency(333);
    scePowerSetBusClockFrequency(166);
    scePowerSetGpuClockFrequency(222);
    scePowerSetGpuXbarClockFrequency(166);
    sceIoMkdir(kDataDirectory, 0777);
    th08_vita_log_begin();
    th08_vita_log("MAIN start clocks arm=%d bus=%d gpu=%d xbar=%d", scePowerGetArmClockFrequency(),
                  scePowerGetBusClockFrequency(), scePowerGetGpuClockFrequency(), scePowerGetGpuXbarClockFrequency());
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
    // The game thread on user core 1; the SDL audio thread (MIDI synth) pins
    // itself to core 2 (linux_compat.cpp AudioCallback), so its TIME_CRITICAL
    // priority never preempts the game.  Threads created later (stage loader)
    // keep the default affinity.
    sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), SCE_KERNEL_CPU_MASK_USER_1);

    th08_vita_startup();

    const SceUID powerTick = sceKernelCreateThread("th08_powertick", PowerTickThread, 64, 0x2000, 0, 0, NULL);
    if (powerTick >= 0)
        sceKernelStartThread(powerTick, 0, NULL);

    // The game's text layer opens the font named here (linux_compat ResolveJapaneseFont).
    setenv("TH08_FONT", th08_vita_font_path(), 1);

    char dataArgument[64];
    snprintf(dataArgument, sizeof(dataArgument), "--data-dir=%s", kDataDirectory);
    char program[] = "th08";
    char *argv[] = {program, dataArgument, NULL};
    th08_vita_log("MAIN game start");
    const int result = th08_headless_runtime_main(2, argv);
    th08_headless_shutdown();
    th08_vita_log("MAIN EXIT ticks=%lu result=%d", (unsigned long)g_th08HeadlessTicks, result);
    sceKernelExitProcess(result);
    return result;
}
