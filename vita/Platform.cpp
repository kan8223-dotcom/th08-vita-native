#include "Platform.hpp"

#include <psp2/io/fcntl.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace
{
constexpr char kLogPath[] = "ux0:data/th08/vita-runtime.log";

void Append(const char *text, int length, bool truncate)
{
    const SceUID fd = sceIoOpen(kLogPath, SCE_O_WRONLY | SCE_O_CREAT | (truncate ? SCE_O_TRUNC : SCE_O_APPEND), 0666);
    if (fd < 0)
        return;
    sceIoWrite(fd, text, length);
    sceIoClose(fd);
}
} // namespace

void th08_vita_log_begin()
{
    Append("", 0, true);
}

void th08_vita_log(const char *format, ...)
{
    char line[512];
    va_list args;
    va_start(args, format);
    int length = std::vsnprintf(line, sizeof(line) - 1, format, args);
    va_end(args);
    if (length < 0)
        return;
    if (length > int(sizeof(line)) - 2)
        length = int(sizeof(line)) - 2;
    line[length++] = '\n';
    Append(line, length, false);
}
