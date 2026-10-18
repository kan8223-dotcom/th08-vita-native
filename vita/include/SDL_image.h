#pragma once
/* TH08 Vita build: textures are decoded by stb_image (d3dx8_compat.cpp,
 * TH08_HEADLESS); this stub only satisfies the remaining SDL_image references. */
#include <SDL.h>

static inline const char *IMG_GetError(void) { return "SDL_image is not linked"; }
static inline SDL_Surface *IMG_Load(const char *) { return NULL; }
static inline SDL_Surface *IMG_Load_RW(SDL_RWops *src, int freesrc)
{
    if (src != NULL && freesrc) SDL_RWclose(src);
    return NULL;
}
