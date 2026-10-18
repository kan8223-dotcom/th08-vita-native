// TH08 r270 on PS Vita: a Direct3D 8 compatibility device drawn with GXM.
//
// The object model and every CPU-side behaviour (lockable surfaces, D3DX
// decode targets, GDI text, CopyRects between CPU surfaces) are the same as
// in the PC build without a renderer, so the game logic sees exactly what it
// sees there (frame-exact title demos).  Drawing goes to a 640x480 render
// target through the GXM core of touhou-modern-vita (GxmRenderer, here
// src/modern/vita), with the
// device-audited TH08 fragment programs:
//   untextured            -> th08_diffuse_a4_f   (alpha >= 4/255, D3DRS_ALPHAREF 4)
//   texture * colour      -> th08_texture_a4_f
//   texture * TFACTOR+fog -> th08_fog_a4_f       (3D background)
// The texture-stage folding is the PSP product's (d3d8_compat.cpp
// EffectiveColor): the non-texture operand becomes the vertex colour and the
// program multiplies it by the texel.  Present scales the target to the
// display with proven_tint_f.
#include "modern/linux/d3d8_internal.hpp"
#include "modern/vita/GxmRenderer.hpp"
#include "modern/vita/gxm_programs.h"

#include <psp2/display.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <new>
#include <pthread.h>
#include <vector>

extern "C" void th08_vita_frame_presented(unsigned long presentIndex);
// Progress counters (vita/main.cpp keeps the system awake while they move).
extern "C" {
volatile const char *g_th08VitaPhase = "init";
volatile unsigned long g_th08VitaPresents, g_th08VitaDraws, g_th08VitaUploads;
volatile unsigned long g_th08VitaLastFormat, g_th08VitaLastWidth, g_th08VitaLastHeight;
volatile unsigned long long g_th08VitaTextUs;
}
extern "C" int th08_vita_display_windowed(void);
#define VITA_PHASE(text) (g_th08VitaPhase = (text))


namespace
{
using touhou::vita::DrawState;
using touhou::vita::Vertex;

const char *kDataDirectory = "ux0:data/th08";

UINT BytesPerPixel(D3DFORMAT format)
{
    switch (format)
    {
    case D3DFMT_R8G8B8: return 3;
    case D3DFMT_R5G6B5:
    case D3DFMT_X1R5G5B5:
    case D3DFMT_A1R5G5B5:
    case D3DFMT_A4R4G4B4: return 2;
    default: return 4;
    }
}

void DecodePixel(const BYTE *source, D3DFORMAT format, BYTE *rgba)
{
    WORD pixel;
    switch (format)
    {
    case D3DFMT_R8G8B8:
        rgba[0] = source[2]; rgba[1] = source[1]; rgba[2] = source[0]; rgba[3] = 255; break;
    case D3DFMT_R5G6B5:
        memcpy(&pixel, source, sizeof(pixel));
        rgba[0] = static_cast<BYTE>(((pixel >> 11) & 31) * 255 / 31);
        rgba[1] = static_cast<BYTE>(((pixel >> 5) & 63) * 255 / 63);
        rgba[2] = static_cast<BYTE>((pixel & 31) * 255 / 31); rgba[3] = 255; break;
    case D3DFMT_X1R5G5B5:
    case D3DFMT_A1R5G5B5:
        memcpy(&pixel, source, sizeof(pixel));
        rgba[0] = static_cast<BYTE>(((pixel >> 10) & 31) * 255 / 31);
        rgba[1] = static_cast<BYTE>(((pixel >> 5) & 31) * 255 / 31);
        rgba[2] = static_cast<BYTE>((pixel & 31) * 255 / 31);
        rgba[3] = format == D3DFMT_A1R5G5B5 && !(pixel & 0x8000) ? 0 : 255; break;
    case D3DFMT_A4R4G4B4:
        memcpy(&pixel, source, sizeof(pixel));
        rgba[0] = static_cast<BYTE>(((pixel >> 8) & 15) * 17);
        rgba[1] = static_cast<BYTE>(((pixel >> 4) & 15) * 17);
        rgba[2] = static_cast<BYTE>((pixel & 15) * 17);
        rgba[3] = static_cast<BYTE>(((pixel >> 12) & 15) * 17); break;
    default:
        rgba[0] = source[2]; rgba[1] = source[1]; rgba[2] = source[0];
        rgba[3] = format == D3DFMT_X8R8G8B8 ? 255 : source[3]; break;
    }
}

void EncodePixel(BYTE *destination, D3DFORMAT format, const BYTE *rgba)
{
    WORD pixel;
    switch (format)
    {
    case D3DFMT_R8G8B8:
        destination[0] = rgba[2]; destination[1] = rgba[1]; destination[2] = rgba[0]; break;
    case D3DFMT_R5G6B5:
        pixel = static_cast<WORD>(((rgba[0] * 31 / 255) << 11) |
                                  ((rgba[1] * 63 / 255) << 5) | (rgba[2] * 31 / 255));
        memcpy(destination, &pixel, sizeof(pixel)); break;
    case D3DFMT_X1R5G5B5:
    case D3DFMT_A1R5G5B5:
        pixel = static_cast<WORD>(((format == D3DFMT_X1R5G5B5 || rgba[3] >= 128) ? 0x8000 : 0) |
                                  ((rgba[0] * 31 / 255) << 10) |
                                  ((rgba[1] * 31 / 255) << 5) | (rgba[2] * 31 / 255));
        memcpy(destination, &pixel, sizeof(pixel)); break;
    case D3DFMT_A4R4G4B4:
        pixel = static_cast<WORD>(((rgba[3] >> 4) << 12) | ((rgba[0] >> 4) << 8) |
                                  ((rgba[1] >> 4) << 4) | (rgba[2] >> 4));
        memcpy(destination, &pixel, sizeof(pixel)); break;
    default:
        destination[0] = rgba[2]; destination[1] = rgba[1]; destination[2] = rgba[0];
        destination[3] = format == D3DFMT_X8R8G8B8 ? 255 : rgba[3]; break;
    }
}

// GXM sampling formats with the D3D8 in-memory layout (little-endian words),
// so a CPU surface uploads with a row copy.  R8G8B8 has no GXM form and is
// widened on upload.
SceGxmTextureFormat GxmFormat(D3DFORMAT format)
{
    switch (format)
    {
    case D3DFMT_R5G6B5: return SCE_GXM_TEXTURE_FORMAT_U5U6U5_RGB;
    case D3DFMT_X1R5G5B5: return SCE_GXM_TEXTURE_FORMAT_X1U5U5U5_1RGB;
    case D3DFMT_A1R5G5B5: return SCE_GXM_TEXTURE_FORMAT_U1U5U5U5_ARGB;
    case D3DFMT_A4R4G4B4: return SCE_GXM_TEXTURE_FORMAT_U4U4U4U4_ARGB;
    case D3DFMT_X8R8G8B8: return SCE_GXM_TEXTURE_FORMAT_X8U8U8U8_1RGB;
    default: return SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ARGB;
    }
}

touhou::vita::Device *gGxm;

// GPU copies are freed only on the main (drawing) thread.  The stage-setup
// worker releases ANM textures; GxmRenderer may wait for or end the scene in
// destroyTexture, which must never run beside the main thread's GXM calls.
pthread_mutex_t gPendingFreeLock = PTHREAD_MUTEX_INITIALIZER;
std::vector<vita2d_texture *> gPendingFree;
void QueueGpuFree(vita2d_texture *texture)
{
    pthread_mutex_lock(&gPendingFreeLock);
    gPendingFree.push_back(texture);
    pthread_mutex_unlock(&gPendingFreeLock);
}
void DrainGpuFrees()
{
    std::vector<vita2d_texture *> frees;
    pthread_mutex_lock(&gPendingFreeLock);
    frees.swap(gPendingFree);
    pthread_mutex_unlock(&gPendingFreeLock);
    for (vita2d_texture *texture : frees) gGxm->destroyTexture(texture);
}

class LinuxTexture;

class LinuxSurface : public IDirect3DSurface8
{
  public:
    LinuxSurface(UINT w, UINT h, D3DFORMAT f, bool back, LinuxTexture *own)
        : refs(1), width(w), height(h), pitch(w * BytesPerPixel(f)), format(f), backbuffer(back), owner(own),
          gpu(nullptr), dirty(true), shadowValid(false)
    {
    }
    ULONG AddRef() { return ++refs; }
    ULONG Release() { ULONG n = --refs; if (!n) delete this; return n; }
    HRESULT GetDesc(D3DSURFACE_DESC *d)
    {
        if (!d) return E_INVALIDARG;
        memset(d, 0, sizeof(*d)); d->Format = format; d->Type = D3DRTYPE_SURFACE;
        d->Size = pitch * height; d->Width = width; d->Height = height; return S_OK;
    }
    bool EnsurePixels()
    {
        if (!pixels.empty()) return true;
        const size_t needed = static_cast<size_t>(pitch) * height;
        if (needed == 0) return false;
        pixels.assign(needed, 0);
        return true;
    }
    bool ReadBackbuffer();
    HRESULT LockRect(D3DLOCKED_RECT *lock, const RECT *rect, DWORD)
    {
        if (!lock || (rect && (rect->left < 0 || rect->top < 0 || rect->right > static_cast<LONG>(width) ||
            rect->bottom > static_cast<LONG>(height) || rect->right <= rect->left || rect->bottom <= rect->top)))
            return E_INVALIDARG;
        if (backbuffer) { if (!ReadBackbuffer()) return E_FAIL; }
        else if (!EnsurePixels()) return E_OUTOFMEMORY;
        lock->Pitch = pitch;
        lock->pBits = pixels.data() + (rect ? rect->top * pitch + rect->left * BytesPerPixel(format) : 0);
        dirty = true;   // a lock may write; the next draw that samples it uploads
        return S_OK;
    }
    HRESULT UnlockRect() { return S_OK; }
    HRESULT GetDC(HDC *dc)
    {
        if (!dc) return E_INVALIDARG;
        *dc = CreateCompatibleDC(NULL);
        return *dc ? S_OK : E_FAIL;
    }
    HRESULT ReleaseDC(HDC dc) { return DeleteDC(dc) ? S_OK : E_FAIL; }
    // The GPU copy, uploaded when the CPU pixels changed since the last upload.
    vita2d_texture *Gpu()
    {
        if (backbuffer || !gGxm) return nullptr;
        g_th08VitaLastFormat = format; g_th08VitaLastWidth = width; g_th08VitaLastHeight = height;
        if (gpu == nullptr)
        {
            VITA_PHASE("texture create");
            gpu = gGxm->createTexture(width, height, false, GxmFormat(format), false);   // uploaded whole just below
            if (gpu == nullptr) return nullptr;
            dirty = true;
        }
        if (dirty)
        {
            if (!EnsurePixels()) return nullptr;
            VITA_PHASE("texture upload");
            ++g_th08VitaUploads;
            if (format == D3DFMT_R8G8B8)
            {
                std::vector<BYTE> wide(static_cast<size_t>(width) * height * 4);
                for (UINT y = 0; y < height; ++y)
                    for (UINT x = 0; x < width; ++x)
                    {
                        const BYTE *s = pixels.data() + y * pitch + x * 3;
                        BYTE *d = wide.data() + (y * width + x) * 4;
                        d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = 255;
                    }
                gGxm->upload(gpu, wide.data(), width * 4);
            }
            else
                gGxm->upload(gpu, pixels.data(), pitch);
            dirty = false;
        }
        return gpu;
    }

    ULONG refs;
    UINT width, height, pitch;
    D3DFORMAT format;
    bool backbuffer;
    LinuxTexture *owner;
    std::vector<BYTE> pixels;
    vita2d_texture *gpu;
    bool dirty;
    bool shadowValid;   // backbuffer: pixels hold this frame's readback

  private:
    ~LinuxSurface()
    {
        if (gpu && gGxm) QueueGpuFree(gpu);
    }
};

class LinuxTexture : public IDirect3DTexture8
{
  public:
    LinuxTexture(UINT w, UINT h, D3DFORMAT format)
        : refs(1), priority(0), surface(new (std::nothrow) LinuxSurface(w, h, format, false, this))
    {
    }
    ULONG AddRef() { return ++refs; }
    ULONG Release() { ULONG n = --refs; if (!n) delete this; return n; }
    DWORD SetPriority(DWORD p) { DWORD old = priority; priority = p; return old; }
    void PreLoad() {}
    HRESULT GetLevelDesc(UINT level, D3DSURFACE_DESC *d) { return level || !surface ? E_INVALIDARG : surface->GetDesc(d); }
    HRESULT GetSurfaceLevel(UINT level, IDirect3DSurface8 **out)
    {
        if (level || !out || !surface) return E_INVALIDARG;
        *out = surface; surface->AddRef(); return S_OK;
    }
    HRESULT LockRect(UINT level, D3DLOCKED_RECT *lock, const RECT *r, DWORD f)
    {
        return level || !surface ? E_INVALIDARG : surface->LockRect(lock, r, f);
    }
    HRESULT UnlockRect(UINT level) { return level || !surface ? E_INVALIDARG : surface->UnlockRect(); }

    ULONG refs;
    DWORD priority;
    LinuxSurface *surface;

  private:
    ~LinuxTexture()
    {
        if (surface) { surface->owner = nullptr; surface->Release(); }
    }
};

class LinuxVertexBuffer : public IDirect3DVertexBuffer8
{
  public:
    explicit LinuxVertexBuffer(UINT size) : refs(1), bytes(size) {}
    ULONG AddRef() { return ++refs; }
    ULONG Release() { ULONG value = --refs; if (value == 0) delete this; return value; }
    HRESULT Lock(UINT offset, UINT size, BYTE **data, DWORD)
    {
        if (data == NULL || offset > bytes.size()) return E_INVALIDARG;
        if (size == 0) size = static_cast<UINT>(bytes.size() - offset);
        if (offset + size > bytes.size()) return E_INVALIDARG;
        *data = bytes.empty() ? NULL : &bytes[offset]; return S_OK;
    }
    HRESULT Unlock() { return S_OK; }
    ULONG refs;
    std::vector<BYTE> bytes;

  private:
    ~LinuxVertexBuffer() {}
};

bool TextureOperationUsesTexture(DWORD operation, DWORD argument1, DWORD argument2)
{
    if (operation == D3DTOP_DISABLE) return false;
    if (operation == D3DTOP_SELECTARG1)
        return (argument1 & D3DTA_SELECTMASK) == D3DTA_TEXTURE;
    return (argument1 & D3DTA_SELECTMASK) == D3DTA_TEXTURE ||
           (argument2 & D3DTA_SELECTMASK) == D3DTA_TEXTURE;
}

UINT VertexCount(D3DPRIMITIVETYPE type, UINT primitiveCount)
{
    if (type == D3DPT_POINTLIST) return primitiveCount;
    if (type == D3DPT_LINELIST) return primitiveCount * 2;
    if (type == D3DPT_LINESTRIP) return primitiveCount + 1;
    if (type == D3DPT_TRIANGLELIST) return primitiveCount * 3;
    return primitiveCount + 2;
}

SceGxmBlendFactor BlendFactor(DWORD function)
{
    switch (function)
    {
    case D3DBLEND_ZERO: return SCE_GXM_BLEND_FACTOR_ZERO;
    case D3DBLEND_ONE: return SCE_GXM_BLEND_FACTOR_ONE;
    case D3DBLEND_SRCCOLOR: return SCE_GXM_BLEND_FACTOR_SRC_COLOR;
    case D3DBLEND_INVSRCCOLOR: return SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case D3DBLEND_SRCALPHA: return SCE_GXM_BLEND_FACTOR_SRC_ALPHA;
    case D3DBLEND_INVSRCALPHA: return SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case D3DBLEND_DESTALPHA: return SCE_GXM_BLEND_FACTOR_DST_ALPHA;
    case D3DBLEND_INVDESTALPHA: return SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    case D3DBLEND_DESTCOLOR: return SCE_GXM_BLEND_FACTOR_DST_COLOR;
    case D3DBLEND_INVDESTCOLOR: return SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
    case D3DBLEND_SRCALPHASAT: return SCE_GXM_BLEND_FACTOR_SRC_ALPHA_SATURATE;
    default: return SCE_GXM_BLEND_FACTOR_ONE;
    }
}

SceGxmDepthFunc DepthFunction(DWORD function)
{
    switch (function)
    {
    case D3DCMP_NEVER: return SCE_GXM_DEPTH_FUNC_NEVER;
    case D3DCMP_LESS: return SCE_GXM_DEPTH_FUNC_LESS;
    case D3DCMP_EQUAL: return SCE_GXM_DEPTH_FUNC_EQUAL;
    case D3DCMP_LESSEQUAL: return SCE_GXM_DEPTH_FUNC_LESS_EQUAL;
    case D3DCMP_GREATER: return SCE_GXM_DEPTH_FUNC_GREATER;
    case D3DCMP_NOTEQUAL: return SCE_GXM_DEPTH_FUNC_NOT_EQUAL;
    case D3DCMP_GREATEREQUAL: return SCE_GXM_DEPTH_FUNC_GREATER_EQUAL;
    default: return SCE_GXM_DEPTH_FUNC_ALWAYS;
    }
}

struct Counters
{
    unsigned long draws, vertices, textured, diffuse, fog, fogDropped, alphaStateMismatch, unsupportedPrimitive;
    unsigned long uploads, backbufferReads, backbufferWrites;
    unsigned long long convertUs, submitUs;
    unsigned long vblankMissed, vblankWorst, lastVcount;
    unsigned long long uploadUs, readUs;
    // Vertex conversion split: [0] general loop, [1] screen-space sprite loop.
    unsigned long long convertUsByPath[2], verticesByPath[2];
};

class LinuxDevice : public IDirect3DDevice8
{
  public:
    explicit LinuxDevice(const D3DPRESENT_PARAMETERS &p)
        : refs(1), backbuffer(nullptr), target(nullptr), texture(nullptr), vertexBuffer(nullptr), fvf(0),
          streamStride(0), ready(false), presentCount(0), frameStartUs(0), markedX(0), markedY(0), markedW(0),
          markedH(0), markedValid(false)
    {
        memset(&viewport, 0, sizeof(viewport));
        memset(renderStates, 0, sizeof(renderStates));
        memset(textureStates, 0, sizeof(textureStates));
        memset(&counters, 0, sizeof(counters));
        memset(&frameCounters, 0, sizeof(frameCounters));
        Identity(&world); Identity(&view); Identity(&projection); Identity(&textureTransform);
        renderStates[D3DRS_TEXTUREFACTOR] = 0xffffffffu;
        renderStates[D3DRS_SRCBLEND] = D3DBLEND_SRCALPHA;
        renderStates[D3DRS_DESTBLEND] = D3DBLEND_INVSRCALPHA;
        renderStates[D3DRS_ZWRITEENABLE] = TRUE;
        renderStates[D3DRS_ZFUNC] = D3DCMP_LESSEQUAL; renderStates[D3DRS_ALPHAFUNC] = D3DCMP_ALWAYS;
        textureStates[D3DTSS_COLOROP] = D3DTOP_MODULATE;
        textureStates[D3DTSS_COLORARG1] = D3DTA_TEXTURE; textureStates[D3DTSS_COLORARG2] = D3DTA_DIFFUSE;
        textureStates[D3DTSS_ALPHAOP] = D3DTOP_MODULATE;
        textureStates[D3DTSS_ALPHAARG1] = D3DTA_TEXTURE; textureStates[D3DTSS_ALPHAARG2] = D3DTA_DIFFUSE;
        textureStates[D3DTSS_ADDRESSU] = D3DTADDRESS_WRAP; textureStates[D3DTSS_ADDRESSV] = D3DTADDRESS_WRAP;
        textureStates[D3DTSS_MINFILTER] = D3DTEXF_POINT; textureStates[D3DTSS_MAGFILTER] = D3DTEXF_POINT;
        ready = ResetInternal(p);
    }
    ULONG AddRef() { return ++refs; }
    ULONG Release() { ULONG n = --refs; if (!n) delete this; return n; }
    HRESULT TestCooperativeLevel() { return ready ? S_OK : E_FAIL; }
    static void Identity(D3DMATRIX *m)
    {
        memset(m, 0, sizeof(*m)); m->_11 = m->_22 = m->_33 = m->_44 = 1.0f;
    }
    bool ResetInternal(const D3DPRESENT_PARAMETERS &p)
    {
        if (backbuffer) backbuffer->Release();
        const UINT w = p.BackBufferWidth ? p.BackBufferWidth : 640, h = p.BackBufferHeight ? p.BackBufferHeight : 480;
        backbuffer = new (std::nothrow) LinuxSurface(
            w, h, p.BackBufferFormat == D3DFMT_UNKNOWN ? D3DFMT_X8R8G8B8 : p.BackBufferFormat, true, nullptr);
        viewport.X = 0; viewport.Y = 0; viewport.Width = w; viewport.Height = h; viewport.MinZ = 0.0f; viewport.MaxZ = 1.0f;
        if (!backbuffer || !gGxm) return false;
        if (target == nullptr)
        {
            target = gGxm->createTexture(w, h, true);
            if (target == nullptr) return false;
        }
        gGxm->target(target);
        ApplyViewport();
        return true;
    }
    HRESULT Reset(D3DPRESENT_PARAMETERS *p)
    {
        if (!p) return E_INVALIDARG;
        ready = ResetInternal(*p);
        return ready ? S_OK : E_FAIL;
    }

    // ---- present -------------------------------------------------------
    HRESULT Present(const RECT *, const RECT *, HWND, const RGNDATA *)
    {
        if (!ready) return E_FAIL;
        ++presentCount;
        g_th08VitaPresents = presentCount;
        VITA_PHASE("present blit");
        // Scale the 640x480 target to the 960x544 display: 4:3 centred in
        // Window mode, the whole display in FullScreen (option menu MODE).
        gGxm->target(nullptr);
        const float height = 544.0f;
        const float width = th08_vita_display_windowed() ? std::floor(backbuffer->width * height / backbuffer->height + 0.5f) : 960.0f;
        const float left = std::floor((960.0f - width) * 0.5f);
        gGxm->viewport(0, 0, 960, 544);
        static const float black[4] = {0, 0, 0, 1};
        gGxm->clear(true, false, black, 1.0f);
        gGxm->viewport(left, 0, width, height);
        Vertex quad[4];
        memset(quad, 0, sizeof(quad));
        const float xy[4][2] = {{-1, 1}, {1, 1}, {-1, -1}, {1, -1}};
        const float uv[4][2] = {{0, 0}, {1, 0}, {0, 1}, {1, 1}};
        for (int i = 0; i < 4; ++i)
        {
            quad[i].position[0] = xy[i][0]; quad[i].position[1] = xy[i][1]; quad[i].position[3] = 1.0f;
            quad[i].uv[0] = uv[i][0]; quad[i].uv[1] = uv[i][1];
            for (int c = 0; c < 4; ++c) quad[i].diffuse[c] = 1.0f;
            quad[i].fog[3] = 1.0f;
        }
        DrawState state;
        state.primitive = SCE_GXM_PRIMITIVE_TRIANGLE_STRIP;
        state.program = DrawState::Program::TextureTint;
        state.blend = false;
        state.linear = true;
        gGxm->draw(quad, 4, target, state);
        VITA_PHASE("present swap");
        gGxm->present();
        {
            // Display refreshes since the previous present: 1 = on time.
            const unsigned long vcount = static_cast<unsigned long>(sceDisplayGetVcount());
            if (counters.lastVcount != 0 && vcount - counters.lastVcount > 1)
            {
                counters.vblankMissed += vcount - counters.lastVcount - 1;
                if (vcount - counters.lastVcount > counters.vblankWorst) counters.vblankWorst = vcount - counters.lastVcount;
            }
            counters.lastVcount = vcount;
        }
        VITA_PHASE("present frees");
        DrainGpuFrees();
        backbuffer->shadowValid = false;
        gGxm->target(target);
        ApplyViewport();
        th08_vita_frame_presented(presentCount);
        VITA_PHASE("game");
        return S_OK;
    }
    HRESULT GetBackBuffer(UINT index, D3DBACKBUFFER_TYPE, IDirect3DSurface8 **out)
    {
        if (index || !out || !backbuffer) return E_INVALIDARG;
        backbuffer->AddRef(); *out = backbuffer; return S_OK;
    }

    // ---- resources ----------------------------------------------------------
    HRESULT CreateTexture(UINT w, UINT h, UINT, DWORD, D3DFORMAT f, D3DPOOL, IDirect3DTexture8 **out)
    {
        if (!out || !w || !h) return E_INVALIDARG;
        if (f == D3DFMT_UNKNOWN) f = D3DFMT_A8R8G8B8;
        LinuxTexture *t = new (std::nothrow) LinuxTexture(w, h, f);
        if (!t || !t->surface) { if (t) t->Release(); return E_OUTOFMEMORY; }
        *out = t; return S_OK;
    }
    HRESULT CreateVertexBuffer(UINT n, DWORD, DWORD, D3DPOOL, IDirect3DVertexBuffer8 **out)
    {
        if (!out) return E_INVALIDARG;
        *out = new (std::nothrow) LinuxVertexBuffer(n);
        return *out ? S_OK : E_OUTOFMEMORY;
    }
    HRESULT CreateSurface(UINT w, UINT h, D3DFORMAT f, IDirect3DSurface8 **out)
    {
        if (!out || !w || !h) return E_INVALIDARG;
        if (f == D3DFMT_UNKNOWN) f = D3DFMT_A8R8G8B8;
        LinuxSurface *s = new (std::nothrow) LinuxSurface(w, h, f, false, nullptr);
        if (!s) return E_OUTOFMEMORY;
        *out = s; return S_OK;
    }
    HRESULT CreateRenderTarget(UINT w, UINT h, D3DFORMAT f, D3DMULTISAMPLE_TYPE, BOOL, IDirect3DSurface8 **out)
    {
        return CreateSurface(w, h, f, out);
    }
    HRESULT CreateImageSurface(UINT w, UINT h, D3DFORMAT f, IDirect3DSurface8 **out) { return CreateSurface(w, h, f, out); }

    // Backbuffer -> CPU: finish the GPU and convert the target (bytes R,G,B,A)
    // to the backbuffer format.  Only captures and screenshots read it.
    bool ReadBackbuffer()
    {
        if (backbuffer->shadowValid) return true;
        if (!backbuffer->EnsurePixels()) return false;
        const UINT w = backbuffer->width, h = backbuffer->height;
        readback.resize(static_cast<size_t>(w) * h * 4);
        VITA_PHASE("backbuffer read");
        const unsigned long long readStart = sceKernelGetProcessTimeWide();
        if (!gGxm->read(target, readback.data(), w * 4)) return false;
        counters.readUs += sceKernelGetProcessTimeWide() - readStart;
        VITA_PHASE("game");
        for (UINT y = 0; y < h; ++y)
            for (UINT x = 0; x < w; ++x)
                EncodePixel(backbuffer->pixels.data() + y * backbuffer->pitch + x * BytesPerPixel(backbuffer->format),
                            backbuffer->format, readback.data() + (y * w + x) * 4);
        backbuffer->shadowValid = true;
        ++counters.backbufferReads;
        return true;
    }

    HRESULT CopyRects(IDirect3DSurface8 *src, const RECT *rects, UINT count, IDirect3DSurface8 *dst, const POINT *points)
    {
        if (!src || !dst) return E_INVALIDARG;
        LinuxSurface *s = static_cast<LinuxSurface *>(src), *d = static_cast<LinuxSurface *>(dst);
        if (!rects) count = 1;
        if (s->backbuffer && !ReadBackbuffer()) return E_FAIL;
        for (UINT i = 0; i < count; ++i)
        {
            RECT r;
            if (rects) r = rects[i];
            else { r.left = 0; r.top = 0; r.right = static_cast<LONG>(s->width); r.bottom = static_cast<LONG>(s->height); }
            POINT p;
            if (points) p = points[i];
            else { p.x = 0; p.y = 0; }
            if (r.left < 0 || r.top < 0 || r.right > static_cast<LONG>(s->width) || r.bottom > static_cast<LONG>(s->height) ||
                r.left >= r.right || r.top >= r.bottom || p.x < 0 || p.y < 0)
                return E_INVALIDARG;
            if (d->backbuffer)
            {
                // CPU surface -> backbuffer: an unblended, untested textured quad.
                if (!BlitToTarget(s, r, p)) return E_FAIL;
                continue;
            }
            if (!s->EnsurePixels() || !d->EnsurePixels()) return E_OUTOFMEMORY;
            const UINT w = std::min<UINT>(r.right - r.left, d->width - std::min<UINT>(p.x, d->width));
            const UINT h = std::min<UINT>(r.bottom - r.top, d->height - std::min<UINT>(p.y, d->height));
            if (s->format == d->format)
            {
                for (UINT y = 0; y < h; ++y)
                    memmove(d->pixels.data() + (p.y + y) * d->pitch + p.x * BytesPerPixel(d->format),
                            s->pixels.data() + (r.top + y) * s->pitch + r.left * BytesPerPixel(s->format),
                            w * BytesPerPixel(s->format));
            }
            else
            {
                for (UINT y = 0; y < h; ++y)
                    for (UINT x = 0; x < w; ++x)
                    {
                        BYTE c[4];
                        DecodePixel(s->pixels.data() + (r.top + y) * s->pitch + (r.left + x) * BytesPerPixel(s->format), s->format, c);
                        EncodePixel(d->pixels.data() + (p.y + y) * d->pitch + (p.x + x) * BytesPerPixel(d->format), d->format, c);
                    }
            }
            d->dirty = true;
        }
        return S_OK;
    }
    bool BlitToTarget(LinuxSurface *s, const RECT &r, const POINT &p)
    {
        vita2d_texture *gpu = s->Gpu();
        if (gpu == nullptr) return false;
        const float x0 = static_cast<float>(p.x), y0 = static_cast<float>(p.y);
        const float x1 = x0 + (r.right - r.left), y1 = y0 + (r.bottom - r.top);
        const float u0 = static_cast<float>(r.left) / s->width, u1 = static_cast<float>(r.right) / s->width;
        const float v0 = static_cast<float>(r.top) / s->height, v1 = static_cast<float>(r.bottom) / s->height;
        const float bw = static_cast<float>(backbuffer->width), bh = static_cast<float>(backbuffer->height);
        gGxm->viewport(0, 0, bw, bh);
        Vertex quad[4];
        memset(quad, 0, sizeof(quad));
        const float xs[4] = {x0, x1, x0, x1}, ys[4] = {y0, y0, y1, y1};
        const float us[4] = {u0, u1, u0, u1}, vs[4] = {v0, v0, v1, v1};
        for (int i = 0; i < 4; ++i)
        {
            quad[i].position[0] = xs[i] * 2.0f / bw - 1.0f;
            quad[i].position[1] = 1.0f - ys[i] * 2.0f / bh;
            quad[i].position[3] = 1.0f;
            quad[i].uv[0] = us[i]; quad[i].uv[1] = vs[i];
            quad[i].fog[3] = 1.0f;
        }
        DrawState state;
        state.primitive = SCE_GXM_PRIMITIVE_TRIANGLE_STRIP;
        state.program = DrawState::Program::TextureTint;
        state.blend = false;
        state.linear = false;
        const bool ok = gGxm->draw(quad, 4, gpu, state);
        ApplyViewport();
        backbuffer->shadowValid = false;
        ++counters.backbufferWrites;
        return ok;
    }

    // ---- state -------------------------------------------------------------
    HRESULT BeginScene() { return S_OK; }
    HRESULT EndScene() { return S_OK; }
    HRESULT Clear(DWORD, const D3DRECT *, DWORD flags, D3DCOLOR color, float z, DWORD)
    {
        const float rgba[4] = {((color >> 16) & 255) / 255.0f, ((color >> 8) & 255) / 255.0f, (color & 255) / 255.0f,
                               ((color >> 24) & 255) / 255.0f};
        // D3D8 clears the viewport rectangle.
        gGxm->clear((flags & D3DCLEAR_TARGET) != 0, (flags & D3DCLEAR_ZBUFFER) != 0, rgba, z,
                    static_cast<int>(viewport.X), static_cast<int>(viewport.Y),
                    static_cast<int>(viewport.Width), static_cast<int>(viewport.Height));
        ApplyViewport();
        backbuffer->shadowValid = false;
        return S_OK;
    }
    HRESULT SetTransform(D3DTRANSFORMSTATETYPE type, const D3DMATRIX *m)
    {
        if (!m) return E_INVALIDARG;
        if (type == D3DTS_WORLD) world = *m;
        else if (type == D3DTS_VIEW) view = *m;
        else if (type == D3DTS_PROJECTION) projection = *m;
        else if (type == D3DTS_TEXTURE0) textureTransform = *m;
        return S_OK;
    }
    void ApplyViewport()
    {
        // D3D8 viewport, shifted half a pixel: D3D samples at integer pixel
        // centres, GXM at half-integer ones (the GL path adds the same 0.5).
        gGxm->viewport(viewport.X + 0.5f, viewport.Y + 0.5f, static_cast<float>(viewport.Width),
                       static_cast<float>(viewport.Height), viewport.MinZ, viewport.MaxZ);
    }
    HRESULT SetViewport(const D3DVIEWPORT8 *v)
    {
        if (!v) return E_INVALIDARG;
        viewport = *v;
        ApplyViewport();
        return S_OK;
    }
    HRESULT GetViewport(D3DVIEWPORT8 *v) { if (!v) return E_INVALIDARG; *v = viewport; return S_OK; }
    HRESULT SetRenderState(D3DRENDERSTATETYPE state, DWORD value)
    {
        if (static_cast<UINT>(state) < 256) renderStates[state] = value;
        return S_OK;
    }
    HRESULT SetTexture(DWORD stage, IDirect3DTexture8 *t)
    {
        if (stage != 0) return S_OK;
        LinuxTexture *next = static_cast<LinuxTexture *>(t);
        if (next) next->AddRef();
        if (texture) texture->Release();
        texture = next;
        return S_OK;
    }
    HRESULT SetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE state, DWORD value)
    {
        if (stage == 0 && static_cast<UINT>(state) < 32) textureStates[state] = value;
        return S_OK;
    }
    HRESULT SetVertexShader(DWORD value) { fvf = value; return S_OK; }
    HRESULT SetStreamSource(UINT stream, IDirect3DVertexBuffer8 *buffer, UINT stride)
    {
        if (stream != 0) return S_OK;
        LinuxVertexBuffer *next = static_cast<LinuxVertexBuffer *>(buffer);
        if (next) next->AddRef();
        if (vertexBuffer) vertexBuffer->Release();
        vertexBuffer = next; streamStride = stride;
        return S_OK;
    }

    // ---- drawing -----------------------------------------------------------
    HRESULT DrawPrimitive(D3DPRIMITIVETYPE type, UINT startVertex, UINT primitiveCount)
    {
        if (!vertexBuffer || !streamStride) return E_FAIL;
        const UINT count = VertexCount(type, primitiveCount);
        const size_t first = static_cast<size_t>(startVertex) * streamStride;
        if (first + static_cast<size_t>(count) * streamStride > vertexBuffer->bytes.size()) return E_INVALIDARG;
        return Draw(type, primitiveCount, vertexBuffer->bytes.data() + first, streamStride);
    }
    HRESULT DrawPrimitiveUP(D3DPRIMITIVETYPE type, UINT primitiveCount, const void *vertices, UINT stride)
    {
        return Draw(type, primitiveCount, static_cast<const BYTE *>(vertices), stride);
    }
    HRESULT DrawIndexedPrimitiveUP(D3DPRIMITIVETYPE type, UINT, UINT, UINT primitiveCount, const void *indices,
                                   D3DFORMAT indexFormat, const void *vertices, UINT stride)
    {
        const UINT count = VertexCount(type, primitiveCount);
        gather.resize(static_cast<size_t>(count) * stride);
        for (UINT i = 0; i < count; ++i)
        {
            const UINT index = indexFormat == D3DFMT_INDEX32 ? static_cast<const DWORD *>(indices)[i]
                                                             : static_cast<const WORD *>(indices)[i];
            memcpy(gather.data() + static_cast<size_t>(i) * stride, static_cast<const BYTE *>(vertices) + static_cast<size_t>(index) * stride, stride);
        }
        return Draw(type, primitiveCount, gather.data(), stride);
    }

    // The PSP product's texture-stage folding (d3d8_compat.cpp EffectiveColor,
    // PSP branch): the texture operand reads as white, the other operand is
    // the vertex colour, and the fragment program multiplies by the texel.
    D3DCOLOR EffectiveColor(D3DCOLOR diffuse) const
    {
        const DWORD factor = renderStates[D3DRS_TEXTUREFACTOR];
        const DWORD colorArg1 = textureStates[D3DTSS_COLORARG1] & D3DTA_SELECTMASK;
        const DWORD colorArg2 = textureStates[D3DTSS_COLORARG2] & D3DTA_SELECTMASK;
        const DWORD alphaArg1 = textureStates[D3DTSS_ALPHAARG1] & D3DTA_SELECTMASK;
        const DWORD alphaArg2 = textureStates[D3DTSS_ALPHAARG2] & D3DTA_SELECTMASK;
        const DWORD color1 = colorArg1 == D3DTA_TEXTURE ? 0xffffffffu : colorArg1 == D3DTA_TFACTOR ? factor : diffuse;
        const DWORD color2 = colorArg2 == D3DTA_TEXTURE ? 0xffffffffu : colorArg2 == D3DTA_TFACTOR ? factor : diffuse;
        const DWORD alpha1 = alphaArg1 == D3DTA_TEXTURE ? 0xffffffffu : alphaArg1 == D3DTA_TFACTOR ? factor : diffuse;
        const DWORD alpha2 = alphaArg2 == D3DTA_TEXTURE ? 0xffffffffu : alphaArg2 == D3DTA_TFACTOR ? factor : diffuse;
        DWORD rgb;
        if (textureStates[D3DTSS_COLOROP] == D3DTOP_MODULATE)
        {
            const DWORD r = (((color1 >> 16) & 255) * ((color2 >> 16) & 255) + 127) / 255;
            const DWORD g = (((color1 >> 8) & 255) * ((color2 >> 8) & 255) + 127) / 255;
            const DWORD b = ((color1 & 255) * (color2 & 255) + 127) / 255;
            rgb = (r << 16) | (g << 8) | b;
        }
        else
            rgb = color1 & 0x00ffffffu;
        DWORD alpha;
        if (textureStates[D3DTSS_ALPHAOP] == D3DTOP_MODULATE)
            alpha = ((((alpha1 >> 24) & 255) * ((alpha2 >> 24) & 255) + 127) / 255) << 24;
        else
            alpha = alpha1 & 0xff000000u;
        return alpha | rgb;
    }

    HRESULT Draw(D3DPRIMITIVETYPE type, UINT primitiveCount, const BYTE *data, UINT stride)
    {
        if (!ready || !data || !primitiveCount) return S_OK;
        SceGxmPrimitiveType primitive;
        if (type == D3DPT_TRIANGLELIST) primitive = SCE_GXM_PRIMITIVE_TRIANGLES;
        else if (type == D3DPT_TRIANGLESTRIP) primitive = SCE_GXM_PRIMITIVE_TRIANGLE_STRIP;
        else if (type == D3DPT_TRIANGLEFAN) primitive = SCE_GXM_PRIMITIVE_TRIANGLE_FAN;
        else { ++counters.unsupportedPrimitive; return S_OK; }
        const UINT count = VertexCount(type, primitiveCount);
        if (count > 65535) return E_INVALIDARG;

        const bool transformed = (fvf & D3DFVF_POSITION_MASK) == D3DFVF_XYZRHW;
        UINT offset = transformed ? 16 : 12;
        if (fvf & D3DFVF_NORMAL) offset += 12;
        if (fvf & D3DFVF_PSIZE) offset += 4;
        const bool hasDiffuse = (fvf & D3DFVF_DIFFUSE) != 0;
        const UINT colorOffset = offset;
        if (hasDiffuse) offset += 4;
        if (fvf & D3DFVF_SPECULAR) offset += 4;
        const bool hasTexture = (fvf & D3DFVF_TEXCOUNT_MASK) != 0;
        const UINT textureOffset = offset;

        const bool textured = texture != nullptr && texture->surface != nullptr &&
                              (TextureOperationUsesTexture(textureStates[D3DTSS_COLOROP], textureStates[D3DTSS_COLORARG1],
                                                           textureStates[D3DTSS_COLORARG2]) ||
                               TextureOperationUsesTexture(textureStates[D3DTSS_ALPHAOP], textureStates[D3DTSS_ALPHAARG1],
                                                           textureStates[D3DTSS_ALPHAARG2]));
        float fogStart = 0.0f, fogEnd = 0.0f;
        memcpy(&fogStart, &renderStates[D3DRS_FOGSTART], sizeof(fogStart));
        memcpy(&fogEnd, &renderStates[D3DRS_FOGEND], sizeof(fogEnd));
        // Screen-space sprites never take the stage fog (PSP product rule).
        bool fog = !transformed && renderStates[D3DRS_FOGENABLE] && renderStates[D3DRS_FOGVERTEXMODE] == D3DFOG_LINEAR &&
                   fogEnd > fogStart;
        const DWORD fogColor = renderStates[D3DRS_FOGCOLOR];
        const float fogRgb[3] = {((fogColor >> 16) & 255) / 255.0f, ((fogColor >> 8) & 255) / 255.0f, (fogColor & 255) / 255.0f};

        // Everything that does not depend on the vertices first: state, the
        // viewport stencil, the texture upload.  Then the vertices are written
        // once, straight into this frame's GPU vertex memory.
        DrawState state;
        state.primitive = primitive;
        state.blend = renderStates[D3DRS_ALPHABLENDENABLE] != 0;
        state.colorSrc = state.alphaSrc = BlendFactor(renderStates[D3DRS_SRCBLEND]);
        state.colorDst = state.alphaDst = BlendFactor(renderStates[D3DRS_DESTBLEND]);
        if (renderStates[D3DRS_ZENABLE])
        {
            state.depthFunc = DepthFunction(renderStates[D3DRS_ZFUNC]);
            state.depthWrite = renderStates[D3DRS_ZWRITEENABLE] != 0;
        }
        else
        {
            state.depthFunc = SCE_GXM_DEPTH_FUNC_ALWAYS;
            state.depthWrite = false;
        }
        state.cull = SCE_GXM_CULL_NONE;
        state.stencilMode = ClipStencil();
        // TH08 enables alpha test once (ref 4, GREATEREQUAL; main.cpp); the
        // programs compile that predicate.  Count any other state.
        if (!renderStates[D3DRS_ALPHATESTENABLE] || renderStates[D3DRS_ALPHAREF] != 4 ||
            renderStates[D3DRS_ALPHAFUNC] != D3DCMP_GREATEREQUAL)
            ++counters.alphaStateMismatch;
        vita2d_texture *gpu = nullptr;
        if (textured)
        {
            const bool wasDirty = texture->surface->dirty;
            const unsigned long long uploadStart = wasDirty ? sceKernelGetProcessTimeWide() : 0;
            gpu = texture->surface->Gpu();
            VITA_PHASE("game");
            if (wasDirty)
            {
                const unsigned long long us = sceKernelGetProcessTimeWide() - uploadStart;
                ++counters.uploads; counters.uploadUs += us;
            }
        }

        const unsigned long long convertStart = sceKernelGetProcessTimeWide();
        // world * view (fog distance) and * projection, once per draw.
        D3DMATRIX worldView, clip;
        if (!transformed)
        {
            Multiply(world, view, &worldView);
            Multiply(worldView, projection, &clip);
        }
        const float invW = 2.0f / static_cast<float>(viewport.Width ? viewport.Width : 1);
        const float invH = 2.0f / static_cast<float>(viewport.Height ? viewport.Height : 1);
        const float zRange = viewport.MaxZ - viewport.MinZ;
        const float fogScale = fog ? 1.0f / (fogEnd - fogStart) : 0.0f;
        const Fold fold = MakeFold();
        const float *lut = ColorTable();

        // Vertex conversion.  Screen-space sprites (XYZRHW, diffuse, one
        // texcoord, 28-byte stride, no fog, colour passed through unchanged:
        // nearly every draw) take a straight-line loop; everything else the
        // general loop.  Same values either way (device A/B 2026-10-18,
        // round 3: 202 vs 351 ns per vertex at 333 MHz).
        const bool spriteCase = transformed && hasDiffuse && hasTexture && !fog && stride == 28 && colorOffset == 16 &&
                                textureOffset == 20 && fold.rgbMode == 1 && fold.alphaMode == 1;
        const UINT outCount = count;
        Vertex *out = gGxm->reserve(outCount);
        if (out == nullptr) return E_FAIL;
        D3DCOLOR firstColor = 0;
        bool uniformColor = true, constantAlpha = true;
        if (spriteCase)
        {
            const float vx = viewport.X, vy = viewport.Y, minZ = viewport.MinZ;
            for (UINT index = 0; index < outCount; ++index)
            {
                const BYTE *vertex = data + static_cast<size_t>(index) * 28;
                float in[3], uv[2];
                D3DCOLOR color;
                memcpy(in, vertex, sizeof(in));
                memcpy(&color, vertex + 16, sizeof(color));
                memcpy(uv, vertex + 20, sizeof(uv));
                if (index == 0) firstColor = color;
                else if (color != firstColor)
                {
                    uniformColor = false;
                    if ((color ^ firstColor) >> 24) constantAlpha = false;
                }
                Vertex &v = out[index];
                v.position[0] = (in[0] - vx) * invW - 1.0f;
                v.position[1] = 1.0f - (in[1] - vy) * invH;
                v.position[2] = zRange != 0.0f ? (in[2] - minZ) / zRange : in[2];
                v.position[3] = 1.0f;
                v.diffuse[0] = lut[(color >> 16) & 255];
                v.diffuse[1] = lut[(color >> 8) & 255];
                v.diffuse[2] = lut[color & 255];
                v.diffuse[3] = lut[color >> 24];
                v.uv[0] = uv[0];
                v.uv[1] = uv[1];
            }
        }
        else
        {
            for (UINT index = 0; index < count; ++index)
            {
                const BYTE *vertex = data + static_cast<size_t>(index) * stride;
                float position[3];
                memcpy(position, vertex, sizeof(position));
                Vertex &v = out[index];
                if (transformed)
                {
                    // Screen pixels relative to the viewport; the GXM viewport is
                    // the D3D one, so this inverts its mapping exactly.
                    v.position[0] = (position[0] - viewport.X) * invW - 1.0f;
                    v.position[1] = 1.0f - (position[1] - viewport.Y) * invH;
                    v.position[2] = zRange != 0.0f ? (position[2] - viewport.MinZ) / zRange : position[2];
                    v.position[3] = 1.0f;
                }
                else
                {
                    const float x = position[0], y = position[1], z = position[2];
                    v.position[0] = x * clip._11 + y * clip._21 + z * clip._31 + clip._41;
                    v.position[1] = x * clip._12 + y * clip._22 + z * clip._32 + clip._42;
                    v.position[2] = x * clip._13 + y * clip._23 + z * clip._33 + clip._43;
                    v.position[3] = x * clip._14 + y * clip._24 + z * clip._34 + clip._44;
                    if (fog)
                    {
                        const float viewZ = x * worldView._13 + y * worldView._23 + z * worldView._33 + worldView._43;
                        v.fog[0] = fogRgb[0]; v.fog[1] = fogRgb[1]; v.fog[2] = fogRgb[2];
                        v.fog[3] = (fogEnd - std::fabs(viewZ)) * fogScale;
                    }
                }
                D3DCOLOR color = hasDiffuse ? *reinterpret_cast<const D3DCOLOR *>(vertex + colorOffset) : 0xffffffffu;
                color = fold.Apply(color);
                if (index == 0) firstColor = color;
                else if (color != firstColor)
                {
                    uniformColor = false;
                    if ((color ^ firstColor) >> 24) constantAlpha = false;
                }
                v.diffuse[0] = lut[(color >> 16) & 255];
                v.diffuse[1] = lut[(color >> 8) & 255];
                v.diffuse[2] = lut[color & 255];
                v.diffuse[3] = lut[color >> 24];
                if (hasTexture)
                {
                    float uv[2];
                    memcpy(uv, vertex + textureOffset, sizeof(uv));
                    if (!transformed)
                    {
                        v.uv[0] = uv[0] * textureTransform._11 + uv[1] * textureTransform._21 + textureTransform._31;
                        v.uv[1] = uv[0] * textureTransform._12 + uv[1] * textureTransform._22 + textureTransform._32;
                    }
                    else
                    {
                        v.uv[0] = uv[0]; v.uv[1] = uv[1];
                    }
                }
                else
                    v.uv[0] = v.uv[1] = 0.0f;
                // specular is read by no packaged program; fog only by Th08Fog.
            }
        }
        {
            const unsigned long long convertUs = sceKernelGetProcessTimeWide() - convertStart;
            counters.convertUs += convertUs;
            counters.convertUsByPath[spriteCase ? 1 : 0] += convertUs;
            counters.verticesByPath[spriteCase ? 1 : 0] += count;
        }

        if (gpu != nullptr)
        {
            state.linear = true;
            state.linearMin = textureStates[D3DTSS_MINFILTER] == D3DTEXF_LINEAR;
            state.linearMag = textureStates[D3DTSS_MAGFILTER] == D3DTEXF_LINEAR;
            state.addressU = textureStates[D3DTSS_ADDRESSU] == D3DTADDRESS_CLAMP ? 2 : 0;
            state.addressV = textureStates[D3DTSS_ADDRESSV] == D3DTADDRESS_CLAMP ? 2 : 0;
            if (fog && uniformColor)
            {
                state.program = DrawState::Program::Th08Fog;
                state.tint[0] = lut[(firstColor >> 16) & 255]; state.tint[1] = lut[(firstColor >> 8) & 255];
                state.tint[2] = lut[firstColor & 255]; state.tint[3] = lut[firstColor >> 24];
                ++counters.fog;
            }
            else
            {
                if (fog) ++counters.fogDropped;
                state.program = DrawState::Program::Th08Texture;
                ++counters.textured;
            }
        }
        else
        {
            if (fog) ++counters.fogDropped;
            state.program = DrawState::Program::Th08Diffuse;
            // Exact constant alpha as a uniform (the interpolator may move a
            // constant across the 3.5/255 boundary); varying alpha interpolates.
            state.tint[0] = lut[firstColor >> 24];
            state.tint[1] = constantAlpha ? 1.0f : 0.0f;
            state.tint[2] = state.tint[3] = 0.0f;
            ++counters.diffuse;
        }
        ++counters.draws;
        counters.vertices += outCount;
        backbuffer->shadowValid = false;
        g_th08VitaDraws = counters.draws;
        VITA_PHASE("draw");
        const unsigned long long submitStart = sceKernelGetProcessTimeWide();
        const bool drawn = gGxm->drawStaged(out, outCount, gpu, state);
        counters.submitUs += sceKernelGetProcessTimeWide() - submitStart;
        VITA_PHASE("game");
        return drawn ? S_OK : E_FAIL;
    }
    // The PSP fold (EffectiveColor) decided once per draw: each of RGB and
    // alpha is a constant, the diffuse value, or diffuse times a constant
    // (diffuse squared when both operands are diffuse).  Same integer
    // rounding as EffectiveColor.
    struct Fold
    {
        // mode: 0 constant, 1 diffuse, 2 diffuse * constant, 3 diffuse * diffuse
        int rgbMode, alphaMode;
        DWORD rgbConst, alphaConst;
        static DWORD Mul(DWORD a, DWORD b, int shift)
        {
            return ((((a >> shift) & 255) * ((b >> shift) & 255) + 127) / 255) << shift;
        }
        DWORD Apply(DWORD diffuse) const
        {
            DWORD rgb, alpha;
            switch (rgbMode)
            {
            case 0: rgb = rgbConst; break;
            case 1: rgb = diffuse & 0x00ffffffu; break;
            case 2: rgb = Mul(diffuse, rgbConst, 16) | Mul(diffuse, rgbConst, 8) | Mul(diffuse, rgbConst, 0); break;
            default: rgb = Mul(diffuse, diffuse, 16) | Mul(diffuse, diffuse, 8) | Mul(diffuse, diffuse, 0); break;
            }
            switch (alphaMode)
            {
            case 0: alpha = alphaConst; break;
            case 1: alpha = diffuse & 0xff000000u; break;
            case 2: alpha = Mul(diffuse, alphaConst, 24); break;
            default: alpha = Mul(diffuse, diffuse, 24); break;
            }
            return alpha | rgb;
        }
    };
    Fold MakeFold() const
    {
        const DWORD factor = renderStates[D3DRS_TEXTUREFACTOR];
        // 0 white (texture operand), 1 factor, 2 diffuse
        auto kind = [](DWORD arg) { arg &= D3DTA_SELECTMASK; return arg == D3DTA_TEXTURE ? 0 : arg == D3DTA_TFACTOR ? 1 : 2; };
        auto constant = [&](int k) { return k == 0 ? 0xffffffffu : factor; };
        Fold f;
        const int c1 = kind(textureStates[D3DTSS_COLORARG1]), c2 = kind(textureStates[D3DTSS_COLORARG2]);
        if (textureStates[D3DTSS_COLOROP] != D3DTOP_MODULATE)
        {
            f.rgbMode = c1 == 2 ? 1 : 0;
            f.rgbConst = constant(c1) & 0x00ffffffu;
        }
        else if (c1 != 2 && c2 != 2)
        {
            f.rgbMode = 0;
            const DWORD a = constant(c1), b = constant(c2);
            f.rgbConst = Fold::Mul(a, b, 16) | Fold::Mul(a, b, 8) | Fold::Mul(a, b, 0);
        }
        else if (c1 == 2 && c2 == 2) { f.rgbMode = 3; f.rgbConst = 0; }
        else
        {
            const DWORD other = constant(c1 == 2 ? c2 : c1);
            f.rgbMode = (other & 0x00ffffffu) == 0x00ffffffu ? 1 : 2;   // x * 255 rounds back to x
            f.rgbConst = other;
        }
        const int a1 = kind(textureStates[D3DTSS_ALPHAARG1]), a2 = kind(textureStates[D3DTSS_ALPHAARG2]);
        if (textureStates[D3DTSS_ALPHAOP] != D3DTOP_MODULATE)
        {
            f.alphaMode = a1 == 2 ? 1 : 0;
            f.alphaConst = constant(a1) & 0xff000000u;
        }
        else if (a1 != 2 && a2 != 2)
        {
            f.alphaMode = 0;
            f.alphaConst = Fold::Mul(constant(a1), constant(a2), 24);
        }
        else if (a1 == 2 && a2 == 2) { f.alphaMode = 3; f.alphaConst = 0; }
        else
        {
            const DWORD other = constant(a1 == 2 ? a2 : a1);
            f.alphaMode = (other >> 24) == 255 ? 1 : 2;
            f.alphaConst = other;
        }
        return f;
    }
    static const float *ColorTable()
    {
        static float table[256];
        static bool ready;
        if (!ready)
        {
            for (int i = 0; i < 256; ++i) table[i] = i * (1.0f / 255.0f);
            ready = true;
        }
        return table;
    }
    static void Multiply(const D3DMATRIX &a, const D3DMATRIX &b, D3DMATRIX *out)
    {
        const float *x = &a._11, *y = &b._11;
        float *r = &out->_11;
        for (int row = 0; row < 4; ++row)
            for (int col = 0; col < 4; ++col)
                r[row * 4 + col] = x[row * 4 + 0] * y[0 * 4 + col] + x[row * 4 + 1] * y[1 * 4 + col] +
                                   x[row * 4 + 2] * y[2 * 4 + col] + x[row * 4 + 3] * y[3 * 4 + col];
    }

    bool ViewportIsFull() const
    {
        return viewport.X == 0 && viewport.Y == 0 && viewport.Width >= backbuffer->width &&
               viewport.Height >= backbuffer->height;
    }
    // Stencil mode for a draw: 0 when the viewport is the whole target,
    // else 1 after (re)marking the viewport rectangle as stencil 1.
    uint8_t ClipStencil()
    {
        if (ViewportIsFull()) return 0;
        if (!markedValid || markedX != (long)viewport.X || markedY != (long)viewport.Y ||
            markedW != (long)viewport.Width || markedH != (long)viewport.Height)
        {
            const float bw = static_cast<float>(backbuffer->width), bh = static_cast<float>(backbuffer->height);
            gGxm->viewport(0, 0, bw, bh);
            MarkStencil(-1.0f, 1.0f, 1.0f, -1.0f, 0);
            const float x0 = viewport.X * 2.0f / bw - 1.0f, x1 = (viewport.X + viewport.Width) * 2.0f / bw - 1.0f;
            const float y0 = 1.0f - viewport.Y * 2.0f / bh, y1 = 1.0f - (viewport.Y + viewport.Height) * 2.0f / bh;
            MarkStencil(x0, y0, x1, y1, 1);
            ApplyViewport();
            markedX = (long)viewport.X; markedY = (long)viewport.Y;
            markedW = (long)viewport.Width; markedH = (long)viewport.Height;
            markedValid = true;
        }
        return 1;
    }
    void MarkStencil(float x0, float y0, float x1, float y1, uint8_t value)
    {
        Vertex quad[4];
        memset(quad, 0, sizeof(quad));
        const float xs[4] = {x0, x1, x0, x1}, ys[4] = {y0, y0, y1, y1};
        for (int i = 0; i < 4; ++i)
        {
            quad[i].position[0] = xs[i]; quad[i].position[1] = ys[i]; quad[i].position[3] = 1.0f;
            quad[i].uv[0] = quad[i].uv[1] = 0.5f; quad[i].fog[3] = 1.0f;
        }
        DrawState state;
        state.primitive = SCE_GXM_PRIMITIVE_TRIANGLE_STRIP;
        state.program = DrawState::Program::TextureTint;
        state.blend = false;
        state.colorMask = SCE_GXM_COLOR_MASK_NONE;
        state.depthFunc = SCE_GXM_DEPTH_FUNC_ALWAYS;
        state.depthWrite = false;
        state.stencilMode = 2;
        state.stencilValue = value;
        gGxm->draw(quad, 4, nullptr, state);
    }

    HRESULT GetDeviceCaps(D3DCAPS8 *caps)
    {
        if (!caps) return E_INVALIDARG;
        memset(caps, 0, sizeof(*caps));
        // Same answers as d3d8_psp_native.cpp / d3d8_null.cpp, so the engine
        // takes the same device-selection path.
        caps->DeviceType = D3DDEVTYPE_HAL;
        caps->Caps2 = D3DCAPS2_CANRENDERWINDOWED;
        caps->PresentationIntervals = D3DPRESENT_INTERVAL_ONE | D3DPRESENT_INTERVAL_IMMEDIATE;
        caps->DevCaps = D3DDEVCAPS_HWTRANSFORMANDLIGHT | D3DDEVCAPS_HWRASTERIZATION |
                        D3DDEVCAPS_TEXTURESYSTEMMEMORY | D3DDEVCAPS_TEXTUREVIDEOMEMORY |
                        D3DDEVCAPS_TLVERTEXSYSTEMMEMORY | D3DDEVCAPS_TLVERTEXVIDEOMEMORY;
        caps->MaxTextureWidth = caps->MaxTextureHeight = 4096;
        caps->MaxTextureBlendStages = 1; caps->MaxSimultaneousTextures = 1;
        caps->MaxPrimitiveCount = 0x100000; caps->MaxStreams = 1; caps->MaxStreamStride = 256;
        caps->TextureOpCaps = D3DTEXOPCAPS_ADD | D3DTEXOPCAPS_MODULATE | D3DTEXOPCAPS_SELECTARG1;
        return S_OK;
    }
    HRESULT ResourceManagerDiscardBytes(DWORD) { return S_OK; }


    ULONG refs;
    LinuxSurface *backbuffer;
    vita2d_texture *target;
    LinuxTexture *texture;
    LinuxVertexBuffer *vertexBuffer;
    DWORD fvf;
    UINT streamStride;
    D3DVIEWPORT8 viewport;
    D3DMATRIX world, view, projection, textureTransform;
    DWORD renderStates[256];
    DWORD textureStates[32];
    bool ready;
    unsigned long presentCount;
    unsigned long long frameStartUs;
    Counters counters, frameCounters;
    std::vector<Vertex> scratch;
    std::vector<BYTE> gather, readback;
    std::vector<unsigned long> dumpFrames;
    // Viewport rectangle currently marked 1 in the target's stencil (D3D8
    // clips every draw to the viewport; GXM's region clip is per 32x32 tile).
    long markedX, markedY, markedW, markedH;
    bool markedValid;

  private:
    ~LinuxDevice()
    {
        if (texture) texture->Release();
        if (vertexBuffer) vertexBuffer->Release();
        if (backbuffer) backbuffer->Release();
        if (target && gGxm) gGxm->destroyTexture(target);
    }
};

LinuxDevice *gDevice;

bool LinuxSurface::ReadBackbuffer()
{
    return gDevice != nullptr && gDevice->ReadBackbuffer();
}

class LinuxDirect3D : public IDirect3D8
{
  public:
    LinuxDirect3D() : refs(1) {}
    ULONG AddRef() { return ++refs; }
    ULONG Release() { ULONG n = --refs; if (!n) delete this; return n; }
    HRESULT GetAdapterDisplayMode(UINT, D3DDISPLAYMODE *m)
    {
        if (!m) return E_INVALIDARG;
        m->Width = 640; m->Height = 480; m->RefreshRate = 60; m->Format = D3DFMT_X8R8G8B8;
        return S_OK;
    }
    HRESULT CheckDeviceFormat(UINT, D3DDEVTYPE, D3DFORMAT, DWORD, D3DRESOURCETYPE, D3DFORMAT) { return S_OK; }
    HRESULT CreateDevice(UINT, D3DDEVTYPE, HWND window, DWORD, D3DPRESENT_PARAMETERS *p, IDirect3DDevice8 **out)
    {
        if (!window || !p || !out) return E_INVALIDARG;
        *out = nullptr;
        if (gGxm == nullptr)
        {
            gGxm = new (std::nothrow) touhou::vita::Device();
            const touhou::vita::Device::ProgramImage vertex = {th08_gxp_draw_v, sizeof(th08_gxp_draw_v)};
            const touhou::vita::Device::ProgramImage tint = {th08_gxp_proven_tint_f, sizeof(th08_gxp_proven_tint_f)};
            const touhou::vita::Device::ProgramImage diffuse = {th08_gxp_th08_diffuse_a4_f, sizeof(th08_gxp_th08_diffuse_a4_f)};
            const touhou::vita::Device::ProgramImage textured = {th08_gxp_th08_texture_a4_f, sizeof(th08_gxp_th08_texture_a4_f)};
            const touhou::vita::Device::ProgramImage fogged = {th08_gxp_th08_fog_a4_f, sizeof(th08_gxp_th08_fog_a4_f)};
            if (gGxm == nullptr || !gGxm->initialize(vertex, tint, diffuse, textured, fogged))
            {
                char path[160];
                snprintf(path, sizeof(path), "%s/vita-gxm.txt", kDataDirectory);
                if (FILE *f = fopen(path, "ab"))
                {
                    fprintf(f, "GXM initialize failed: %s\n", gGxm ? gGxm->error() : "allocation");
                    fclose(f);
                }
                return E_FAIL;
            }
        }
        LinuxDevice *d = new (std::nothrow) LinuxDevice(*p);
        if (!d) return E_OUTOFMEMORY;
        if (!d->ready) { d->Release(); return E_FAIL; }
        gDevice = d;
        *out = d; return S_OK;
    }
    ULONG refs;

  private:
    ~LinuxDirect3D() {}
};
} // namespace

extern "C" IDirect3D8 *Direct3DCreate8(UINT version)
{
    return version == D3D_SDK_VERSION ? new (std::nothrow) LinuxDirect3D() : nullptr;
}

bool th08_linux_surface_access(IDirect3DSurface8 *raw, LinuxSurfaceAccess *out, bool readBackbuffer)
{
    if (!raw || !out) return false;
    LinuxSurface *s = static_cast<LinuxSurface *>(raw);
    if (s->backbuffer && readBackbuffer) { if (!s->ReadBackbuffer()) return false; }
    else if (!s->EnsurePixels()) return false;
    out->pixels = s->pixels.data(); out->width = s->width; out->height = s->height; out->pitch = s->pitch; out->format = s->format;
    return true;
}

void th08_linux_surface_access_end(IDirect3DSurface8 *) {}
void th08_linux_surface_changed(IDirect3DSurface8 *raw)
{
    if (raw) static_cast<LinuxSurface *>(raw)->dirty = true;
}
void th08_linux_texture_mark_static(IDirect3DTexture8 *) {}
