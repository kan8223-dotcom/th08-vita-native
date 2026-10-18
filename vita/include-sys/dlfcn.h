#pragma once
/* TH08 Vita build: no dynamic loading (LoadLibraryA compat returns NULL). */
#define RTLD_NOW 2
#define RTLD_LAZY 1
static inline void *dlopen(const char *, int) { return 0; }
static inline void *dlsym(void *, const char *) { return 0; }
static inline int dlclose(void *) { return 0; }
static inline const char *dlerror(void) { return "no dlopen on the Vita"; }
