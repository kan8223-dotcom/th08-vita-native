#pragma once
/* TH08 Vita build: no system font lookup.  FcInit() fails, so
 * ResolveJapaneseFont() uses only TH08_FONT (set by vita/main.cpp). */
typedef unsigned char FcChar8;
typedef int FcBool;
typedef struct _FcPattern FcPattern;
typedef struct _FcConfig FcConfig;
typedef enum { FcResultMatch, FcResultNoMatch, FcResultTypeMismatch, FcResultNoId, FcResultOutOfMemory } FcResult;
typedef enum { FcMatchPattern, FcMatchFont, FcMatchScan } FcMatchKind;
#define FC_FAMILY "family"
#define FC_FILE "file"
#define FC_LANG "lang"
#define FC_SPACING "spacing"
#define FC_MONO 100

static inline FcBool FcInit(void) { return 0; }
static inline FcPattern *FcPatternCreate(void) { return 0; }
static inline FcBool FcPatternAddString(FcPattern *, const char *, const FcChar8 *) { return 0; }
static inline FcBool FcPatternAddInteger(FcPattern *, const char *, int) { return 0; }
static inline FcBool FcConfigSubstitute(FcConfig *, FcPattern *, FcMatchKind) { return 0; }
static inline void FcDefaultSubstitute(FcPattern *) {}
static inline FcPattern *FcFontMatch(FcConfig *, FcPattern *, FcResult *result)
{
    if (result != 0) *result = FcResultNoMatch;
    return 0;
}
static inline void FcPatternDestroy(FcPattern *) {}
static inline FcResult FcPatternGetString(FcPattern *, const char *, int, FcChar8 **) { return FcResultNoMatch; }
