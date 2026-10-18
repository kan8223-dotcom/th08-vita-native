// PC equality test for src/modern/vita/text_fast.hpp (Vita text path):
//   g++ -O2 -std=c++17 -Isrc tools/text_fast_test.cpp -o /tmp/text_fast_test && /tmp/text_fast_test
// InvertAlpha1555 vs the decompiled reference (TextHelper.cpp generic loop,
// bitfields and integer division); CompositeOne (full-coverage shortcut) vs the
// previous composite, over random 1-5 pass outline/body sequences.
#include "modern/vita/text_fast.hpp"
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

struct A1R5G5B5
{
    uint16_t blue : 5;
    uint16_t green : 5;
    uint16_t red : 5;
    uint16_t alpha : 1;
};
static void ReferenceInvert(uint8_t *bufferRegion, int regionByteCount, bool useGentleColorFalloff)
{
    A1R5G5B5 *bufferCursor;
    int byteOffset, adjustedChannel;
    for (bufferCursor = (A1R5G5B5 *)bufferRegion, byteOffset = 0; byteOffset < regionByteCount; byteOffset += 2, bufferCursor += 1)
    {
        bufferCursor->alpha ^= 1;
        if (bufferCursor->alpha)
        {
            if (!useGentleColorFalloff)
            {
                if (bufferCursor->red >= bufferCursor->blue)
                {
                    adjustedChannel = bufferCursor->red - bufferCursor->red * byteOffset * 2 / regionByteCount / 3;
                    bufferCursor->red = adjustedChannel >= 0x20 ? 0x1f : adjustedChannel;
                    adjustedChannel = bufferCursor->green - bufferCursor->green * byteOffset * 2 / regionByteCount / 3;
                    bufferCursor->green = adjustedChannel >= 0x20 ? 0x1f : adjustedChannel;
                }
                else
                {
                    adjustedChannel = bufferCursor->blue - bufferCursor->blue * byteOffset / regionByteCount / 2;
                    bufferCursor->blue = adjustedChannel >= 0x20 ? 0x1f : adjustedChannel;
                    adjustedChannel = bufferCursor->green - bufferCursor->green * byteOffset / regionByteCount / 2;
                    bufferCursor->green = adjustedChannel >= 0x20 ? 0x1f : adjustedChannel;
                }
            }
            else
            {
                if (bufferCursor->red >= bufferCursor->blue)
                {
                    adjustedChannel = bufferCursor->red - bufferCursor->red * byteOffset / regionByteCount / 4;
                    bufferCursor->red = adjustedChannel >= 0x20 ? 0x1f : adjustedChannel;
                    adjustedChannel = bufferCursor->green - bufferCursor->green * byteOffset / regionByteCount / 4;
                    bufferCursor->green = adjustedChannel >= 0x20 ? 0x1f : adjustedChannel;
                }
                else
                {
                    adjustedChannel = bufferCursor->blue - bufferCursor->blue * byteOffset / regionByteCount / 4;
                    bufferCursor->blue = adjustedChannel >= 0x20 ? 0x1f : adjustedChannel;
                    adjustedChannel = bufferCursor->green - bufferCursor->green * byteOffset / regionByteCount / 4;
                    bufferCursor->green = adjustedChannel >= 0x20 ? 0x1f : adjustedChannel;
                }
            }
        }
        else
        {
            bufferCursor->red = 0;
            bufferCursor->green = 0;
            bufferCursor->blue = 0;
        }
    }
}

// The composite as in linux_compat.cpp before the full-coverage shortcut.
static void ReferenceComposite(const th08text::Bitmap &b, int x, int y, uint32_t color, const th08text::Mask &m)
{
    using th08text::Div255;
    using th08text::kExpand5;
    const int column0 = x < 0 ? -x : 0, row0 = y < 0 ? -y : 0;
    const int column1 = m.width < b.width - x ? m.width : b.width - x;
    const int row1 = m.height < b.height - y ? m.height : b.height - y;
    const int red = color & 0xff, green = (color >> 8) & 0xff, blue = (color >> 16) & 0xff;
    for (int row = row0; row < row1; ++row)
    {
        const uint8_t *source = m.pixels + row * m.pitch + 3;
        uint8_t *line = b.pixels + (y + row) * b.pitch;
        for (int column = column0; column < column1; ++column)
        {
            const int coverage = source[column * 4];
            if (coverage == 0) continue;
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

int main()
{
    std::mt19937 rng(20261019);
    long invertCases = 0, invertBad = 0, compCases = 0, compBad = 0;
    // InvertAlpha: random rasters like the text buffer (mostly 0x0000/0x8000,
    // text pixels, random noise), the game's sizes (width*2 * rows*2 bytes).
    for (int iter = 0; iter < 20000; ++iter)
    {
        const int width = 2 + (rng() % 1024), rows = 1 + (rng() % 70);
        const int bytes = width * rows * 2;
        std::vector<uint8_t> a(bytes), b;
        const int style = rng() % 4;
        for (int i = 0; i < bytes; i += 2)
        {
            uint16_t w;
            const unsigned r = rng();
            if (style == 0) w = (uint16_t)r;
            else if (style == 1) w = (r & 7) == 0 ? (uint16_t)(r >> 8) : ((r & 8) ? 0x8000 : 0x0000);
            else if (style == 2) w = (r % 64) == 0 ? (uint16_t)(r >> 8) : 0x0000;
            else w = (r % 100) < 3 ? (uint16_t)(r >> 8) : 0x8000;
            memcpy(&a[i], &w, 2);
        }
        b = a;
        const bool gentle = rng() & 1;
        ReferenceInvert(a.data(), bytes, gentle);
        th08text::InvertAlpha1555(b.data(), bytes, gentle);
        ++invertCases;
        if (a != b) { if (invertBad++ < 5) printf("invert mismatch width=%d rows=%d style=%d gentle=%d\n", width, rows, style, gentle); }
    }
    // Composite: 5 passes (outline offsets then body) of a random mask, 16 and 32 bits.
    for (int iter = 0; iter < 20000; ++iter)
    {
        const int bits = (rng() & 1) ? 16 : 32;
        const int bw = 4 + rng() % 300, bh = 4 + rng() % 80;
        const int pitch = ((bw * bits + 31) / 32) * 4;
        std::vector<uint8_t> p1(pitch * bh), p2;
        for (auto &v : p1) v = (uint8_t)rng();
        p2 = p1;
        const int mw = 1 + rng() % 260, mh = 1 + rng() % 70;
        std::vector<uint8_t> mask(mw * mh * 4);
        for (auto &v : mask) { const unsigned r = rng(); v = (r % 3) == 0 ? 0 : (r % 5) == 0 ? 255 : (uint8_t)(r >> 8); }
        th08text::Mask m = {mask.data(), mw, mh, mw * 4};
        const int bx = (int)(rng() % 40) - 10, by = (int)(rng() % 20) - 6;
        const int count = 1 + rng() % 5;
        int xs[5] = {bx + 4, bx, bx + 2, bx + 2, bx + 2}, ys[5] = {by + 2, by + 2, by, by + 4, by + 2};
        if (rng() & 1) { int ax[5] = {bx + 3, bx + 1, bx + 2, bx + 2, bx + 2}, ay[5] = {by + 2, by + 2, by + 1, by + 3, by + 2};
                         memcpy(xs, ax, sizeof(xs)); memcpy(ys, ay, sizeof(ys)); }
        uint32_t colors[5] = {0, 0, 0, 0, (uint32_t)rng() & 0xffffff};
        if (rng() % 4 == 0) for (auto &c : colors) c = rng() & 0xffffff;
        th08text::Bitmap b1 = {p1.data(), bw, bh, pitch, bits}, b2 = {p2.data(), bw, bh, pitch, bits};
        for (int k = 0; k < count; ++k) ReferenceComposite(b1, xs[k], ys[k], colors[k], m);
        for (int k = 0; k < count; ++k) th08text::CompositeOne(b2, xs[k], ys[k], colors[k], m);
        ++compCases;
        if (p1 != p2) { if (compBad++ < 5) printf("composite mismatch bits=%d bw=%d bh=%d mw=%d mh=%d count=%d\n", bits, bw, bh, mw, mh, count); }
    }
    printf("invert cases=%ld mismatches=%ld | composite cases=%ld mismatches=%ld\n", invertCases, invertBad, compCases, compBad);
    return invertBad || compBad;
}
