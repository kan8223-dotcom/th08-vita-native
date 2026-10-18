// TH08 Vita text path: same-pixel fast versions of the GDI text composite and
// TextHelper::InvertAlpha (A1R5G5B5).  Portable C++ (GCC vector extensions
// become NEON on the Vita) so tools/text_fast_test.cpp checks them on the PC
// against the reference code, bit for bit.
#pragma once
#include <cstdint>
#include <cstring>

namespace th08text
{
// floor(n / 255) for 0 <= n <= 65025 (checked for every n), and x * 255 / 31.
inline int Div255(int n) { return (n + (n >> 8) + 1) >> 8; }
static const int kExpand5[32] = {0,   8,   16,  24,  32,  41,  49,  57,  65,  74,  82,  90,  98,  106, 115, 123,
                                 131, 139, 148, 156, 164, 172, 180, 189, 197, 205, 213, 222, 230, 238, 246, 255};

struct Bitmap
{
    uint8_t *pixels;
    int width, height, pitch, bits;   // bits 16 (A1R5G5B5 storage) or 32
};
struct Mask
{
    const uint8_t *pixels;   // 4 bytes per pixel, coverage in byte 3
    int width, height, pitch;
};

// One pass: the GDI text blend of `mask` at (x, y) in `color` (COLORREF),
// clipped to the bitmap (linux_compat.cpp CompositeGdiTextMask).  Full-coverage
// pixels take the colour directly (exact); `reference` disables that shortcut
// (the device diag build checks one against the other).
inline void CompositeOne(const Bitmap &b, int x, int y, uint32_t color, const Mask &m, bool reference = false)
{
    if (b.bits != 16 && b.bits != 32) return;
    const int column0 = x < 0 ? -x : 0, row0 = y < 0 ? -y : 0;
    const int column1 = m.width < b.width - x ? m.width : b.width - x;
    const int row1 = m.height < b.height - y ? m.height : b.height - y;
    const int red = color & 0xff, green = (color >> 8) & 0xff, blue = (color >> 16) & 0xff;
    // Full coverage gives the colour itself (Div255(255 * c) == c exactly).
    const uint16_t full16 = static_cast<uint16_t>(((red >> 3) << 10) | ((green >> 3) << 5) | (blue >> 3));
    for (int row = row0; row < row1; ++row)
    {
        const uint8_t *source = m.pixels + row * m.pitch + 3;
        uint8_t *line = b.pixels + (y + row) * b.pitch;
        for (int column = column0; column < column1; ++column)
        {
            const int coverage = source[column * 4];
            if (coverage == 0) continue;
            if (coverage == 255 && !reference)
            {
                if (b.bits == 16)
                    memcpy(line + (x + column) * 2, &full16, sizeof(full16));
                else
                {
                    uint8_t *pixel = line + (x + column) * 4;
                    pixel[0] = static_cast<uint8_t>(blue); pixel[1] = static_cast<uint8_t>(green);
                    pixel[2] = static_cast<uint8_t>(red); pixel[3] = 0;
                }
                continue;
            }
            const int inverse = 255 - coverage;
            if (b.bits == 16)
            {
                uint8_t *pixel = line + (x + column) * 2;
                uint16_t packed;
                memcpy(&packed, pixel, sizeof(packed));
                const int r = Div255(kExpand5[(packed >> 10) & 0x1f] * inverse + red * coverage);
                const int g = Div255(kExpand5[(packed >> 5) & 0x1f] * inverse + green * coverage);
                const int bl = Div255(kExpand5[packed & 0x1f] * inverse + blue * coverage);
                packed = static_cast<uint16_t>(((r >> 3) << 10) | ((g >> 3) << 5) | (bl >> 3));
                memcpy(pixel, &packed, sizeof(packed));
            }
            else
            {
                uint8_t *pixel = line + (x + column) * 4;
                pixel[0] = static_cast<uint8_t>(Div255(pixel[0] * inverse + blue * coverage));
                pixel[1] = static_cast<uint8_t>(Div255(pixel[1] * inverse + green * coverage));
                pixel[2] = static_cast<uint8_t>(Div255(pixel[2] * inverse + red * coverage));
                pixel[3] = 0;
            }
        }
    }
}

// TextHelper::InvertAlpha for A1R5G5B5 (bit 15 alpha, then 5:5:5 red, green,
// blue), exact: the reciprocal divisions of the Vita path, and whole blocks of
// eight pixels at once when every one of them takes the colour-free exit
// (alpha toggled to 0, or a zero colour), where the result is the toggled alpha
// bit alone.
inline void InvertAlpha1555(uint8_t *region, int32_t regionByteCount, bool gentle, bool scalarOnly = false)
{
    const uint32_t divisorRed = 3u * (uint32_t)regionByteCount, divisorBlue = 2u * (uint32_t)regionByteCount,
                   divisorGentle = 4u * (uint32_t)regionByteCount;
    const uint32_t inverseRed = (uint32_t)(0xFFFFFFFFull / divisorRed), inverseBlue = (uint32_t)(0xFFFFFFFFull / divisorBlue),
                   inverseGentle = (uint32_t)(0xFFFFFFFFull / divisorGentle);
    struct Exact
    {
        static inline int32_t Div(uint32_t n, uint32_t d, uint32_t inv)
        {
            uint32_t q = (uint32_t)(((unsigned long long)n * inv) >> 32);
            if ((unsigned long long)(q + 1) * d <= n) ++q;
            return (int32_t)q;
        }
    };
    auto pixelAt = [&](int32_t byteOffset) {
        uint16_t word;
        memcpy(&word, region + byteOffset, 2);
        const uint16_t toggled = (uint16_t)(word ^ 0x8000u);
        if ((toggled & 0x8000u) == 0 || (toggled & 0x7fffu) == 0)
        {
            word = (toggled & 0x8000u) ? toggled : 0;
            memcpy(region + byteOffset, &word, 2);
            return;
        }
        int red = (toggled >> 10) & 0x1f, green = (toggled >> 5) & 0x1f, blue = toggled & 0x1f;
        const uint32_t offset = (uint32_t)byteOffset;
        int adjusted;
        if (!gentle)
        {
            if (red >= blue)
            {
                adjusted = red - Exact::Div(red * offset * 2, divisorRed, inverseRed);
                red = adjusted >= 0x20 ? 0x1f : adjusted;
                adjusted = green - Exact::Div(green * offset * 2, divisorRed, inverseRed);
                green = adjusted >= 0x20 ? 0x1f : adjusted;
            }
            else
            {
                adjusted = blue - Exact::Div(blue * offset, divisorBlue, inverseBlue);
                blue = adjusted >= 0x20 ? 0x1f : adjusted;
                adjusted = green - Exact::Div(green * offset, divisorBlue, inverseBlue);
                green = adjusted >= 0x20 ? 0x1f : adjusted;
            }
        }
        else
        {
            if (red >= blue)
            {
                adjusted = red - Exact::Div(red * offset, divisorGentle, inverseGentle);
                red = adjusted >= 0x20 ? 0x1f : adjusted;
                adjusted = green - Exact::Div(green * offset, divisorGentle, inverseGentle);
                green = adjusted >= 0x20 ? 0x1f : adjusted;
            }
            else
            {
                adjusted = blue - Exact::Div(blue * offset, divisorGentle, inverseGentle);
                blue = adjusted >= 0x20 ? 0x1f : adjusted;
                adjusted = green - Exact::Div(green * offset, divisorGentle, inverseGentle);
                green = adjusted >= 0x20 ? 0x1f : adjusted;
            }
        }
        // Bitfield stores keep the low five bits of each channel.
        word = (uint16_t)(0x8000u | ((red & 0x1f) << 10) | ((green & 0x1f) << 5) | (blue & 0x1f));
        memcpy(region + byteOffset, &word, 2);
    };
    typedef uint16_t V8 __attribute__((vector_size(16)));
    int32_t byteOffset = 0;
    if (scalarOnly)
    {
        for (; byteOffset < regionByteCount; byteOffset += 2) pixelAt(byteOffset);
        return;
    }
    for (; byteOffset + 16 <= regionByteCount; byteOffset += 16)
    {
        V8 word;
        memcpy(&word, region + byteOffset, 16);
        const V8 toggled = word ^ (uint16_t)0x8000u;
        const V8 alpha = toggled & (uint16_t)0x8000u;
        const V8 colour = toggled & (uint16_t)0x7fffu;
        const V8 slow = (V8)((alpha != (uint16_t)0) & (colour != (uint16_t)0));
        uint64_t any[2];
        memcpy(any, &slow, 16);
        if ((any[0] | any[1]) == 0)
        {
            memcpy(region + byteOffset, &alpha, 16);
            continue;
        }
        for (int i = 0; i < 16; i += 2) pixelAt(byteOffset + i);
    }
    for (; byteOffset < regionByteCount; byteOffset += 2) pixelAt(byteOffset);
}
} // namespace th08text
