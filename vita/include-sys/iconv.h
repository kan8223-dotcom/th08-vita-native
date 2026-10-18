#pragma once
/* TH08 Vita build: no iconv; CP932 text is converted with the compact table
 * in linux_compat.cpp (cp932_compact.generated.hpp). */
#include <stddef.h>
typedef void *iconv_t;
static inline iconv_t iconv_open(const char *, const char *) { return (iconv_t)-1; }
static inline size_t iconv(iconv_t, char **, size_t *, char **, size_t *) { return (size_t)-1; }
static inline int iconv_close(iconv_t) { return 0; }
