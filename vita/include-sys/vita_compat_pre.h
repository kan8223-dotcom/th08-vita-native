#pragma once
/* Forced include for the TH08 Vita build: POSIX declarations the
 * compatibility layer uses that the Vita newlib headers do not provide. */
#include <sys/types.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
ssize_t readlink(const char *path, char *buffer, size_t size);
#ifdef __cplusplus
}
#endif
#include <limits.h>
#ifndef PATH_MAX
#define PATH_MAX 1024
#endif
