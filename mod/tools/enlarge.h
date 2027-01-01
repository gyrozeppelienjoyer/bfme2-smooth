// Shared by upscale.cpp (UI pictures) and upscale_world.cpp (everything else): loading and the 2x filter.
#pragma once
#define NOMINMAX
#include <windows.h>
#include <d3d9.h>
#include <stdio.h>
#include <math.h>
#include <vector>
#include <string>
#include <algorithm>
#include <thread>
#include <atomic>
#include <mutex>

// d3dx9_27.dll is the version the game uses itself; its headers are no longer part of the Windows SDK
struct ImageInfo { UINT w, h, depth, mips; D3DFORMAT fmt; D3DRESOURCETYPE type; int file; };
typedef HRESULT(WINAPI *GetInfo)(const void *, UINT, ImageInfo *);
typedef HRESULT(WINAPI *LoadSurface)(IDirect3DSurface9 *, const PALETTEENTRY *, const RECT *, const void *, UINT, const RECT *, DWORD, D3DCOLOR, ImageInfo *);
typedef HRESULT(WINAPI *Filter)(IDirect3DBaseTexture9 *, const PALETTEENTRY *, UINT, DWORD);
typedef HRESULT(WINAPI *SaveTex)(const char *, int, IDirect3DBaseTexture9 *, const PALETTEENTRY *);
typedef HRESULT(WINAPI *LoadFromSurf)(IDirect3DSurface9 *, const PALETTEENTRY *, const RECT *, IDirect3DSurface9 *, const PALETTEENTRY *, const RECT *, DWORD, D3DCOLOR);

struct Px { float c[4]; };                          // r g b a, 0..1, colour multiplied by alpha
struct Image { int w = 0, h = 0; std::vector<Px> p; Px &at(int x, int y) { return p[(size_t)y * w + x]; } const Px &at(int x, int y) const { return p[(size_t)y * w + x]; } };

static float Luma(const Px &p) { return 0.3f * p.c[0] + 0.55f * p.c[1] + 0.15f * p.c[2] + 0.35f * p.c[3]; }
static float Lanczos2(float d2)                     // cheap window, argument = distance squared, 0 beyond 2
{
    if (d2 >= 4) return 0;
    float d = sqrtf(d2); if (d < 1e-4f) return 1;
    float a = 3.14159265f * d; return sinf(a) / a * sinf(a / 2) / (a / 2);
}

// 2x with a kernel that is stretched along edges, so edges stay sharp and don't turn into stairs.
// Works inside one cell only: neighbours in a picture sheet must not bleed into each other.
// wrapX, wrapY: the picture repeats in that direction.
// natural: for stone, bark, cloth. Follows an edge only where the surroundings agree on one; in noise it would
// paint little worms.
static int Side(int v, int lo, int hi, bool wrap) { return wrap ? lo + ((v - lo) % (hi - lo) + (hi - lo)) % (hi - lo) : std::clamp(v, lo, hi - 1); }
static void UpscaleCell(const Image &in, Image &out, int x0, int y0, int x1, int y1, bool wrapX = false, bool wrapY = false, bool natural = false)
{
    auto get = [&](int x, int y) -> const Px & { return in.at(Side(x, x0, x1, wrapX), Side(y, y0, y1, wrapY)); };
    const int reach = natural ? 1 : 0; const float fall = natural ? 0.35f : 0.7f;
    for (int oy = y0 * 2; oy < y1 * 2; oy++)
        for (int ox = x0 * 2; ox < x1 * 2; ox++)
        {
            float fx = (ox + 0.5f) / 2 - 0.5f, fy = (oy + 0.5f) / 2 - 0.5f;
            int ix = (int)floorf(fx), iy = (int)floorf(fy);
            float a = 0, b = 0, c = 0;              // how the brightness changes around here
            for (int y = iy - 1 - reach; y <= iy + 2 + reach; y++)
                for (int x = ix - 1 - reach; x <= ix + 2 + reach; x++)
                {
                    float gx = Luma(get(x + 1, y)) - Luma(get(x - 1, y)), gy = Luma(get(x, y + 1)) - Luma(get(x, y - 1));
                    float d = (x - fx) * (x - fx) + (y - fy) * (y - fy), w = expf(-d * fall);
                    a += w * gx * gx; b += w * gx * gy; c += w * gy * gy;
                }
            float t = sqrtf((a - c) * (a - c) + 4 * b * b), l1 = (a + c + t) / 2, l2 = (a + c - t) / 2;
            float strength = l1 > 1e-5f ? (l1 - l2) / (l1 + l2 + 2e-4f) : 0;    // 0 = no clear direction
            if (natural) { float q = std::clamp((strength - 0.45f) / 0.45f, 0.f, 1.f); strength = q * q * (3 - 2 * q); }
            float ang = 0.5f * atan2f(2 * b, a - c), nx = cosf(ang), ny = sinf(ang);
            float across = 1 + 0.12f * strength, along = 1 - 0.42f * strength;
            Px s = {}, lo, hi; float ws = 0;
            for (int k = 0; k < 4; k++) { lo.c[k] = 9; hi.c[k] = -9; }
            for (int y = iy - 2; y <= iy + 3; y++)
                for (int x = ix - 2; x <= ix + 3; x++)
                {
                    float dx = x - fx, dy = y - fy, u = (dx * nx + dy * ny) * across, v = (-dx * ny + dy * nx) * along;
                    float w = Lanczos2(u * u + v * v);
                    const Px &p = get(x, y);
                    for (int k = 0; k < 4; k++) s.c[k] += w * p.c[k];
                    ws += w;
                    if (x >= ix && x <= ix + 1 && y >= iy && y <= iy + 1)
                        for (int k = 0; k < 4; k++) { lo.c[k] = std::min(lo.c[k], p.c[k]); hi.c[k] = std::max(hi.c[k], p.c[k]); }
                }
            Px &o = out.at(ox, oy);
            for (int k = 0; k < 4; k++) { float m = (hi.c[k] - lo.c[k]) * 0.08f; o.c[k] = std::clamp(s.c[k] / ws, std::max(0.f, lo.c[k] - m), std::min(1.f, hi.c[k] + m)); }
        }
}

// Light sharpening that never goes past the values around a pixel.
static void SharpenCell(const Image &in, Image &out, int x0, int y0, int x1, int y1, float amount, bool wrapX = false, bool wrapY = false)
{
    auto get = [&](int x, int y) -> const Px & { return in.at(Side(x, x0, x1, wrapX), Side(y, y0, y1, wrapY)); };
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++)
        {
            const Px *n[5] = { &get(x, y), &get(x - 1, y), &get(x + 1, y), &get(x, y - 1), &get(x, y + 1) };
            for (int k = 0; k < 4; k++)
            {
                float mn = 9, mx = -9, sum = 0;
                for (int i = 0; i < 5; i++) { mn = std::min(mn, n[i]->c[k]); mx = std::max(mx, n[i]->c[k]); if (i) sum += n[i]->c[k]; }
                float e = n[0]->c[k], v = e + amount * (e - sum / 4) * (k == 3 ? 0.5f : 1.f);
                out.at(x, y).c[k] = std::clamp(v, mn, mx);
            }
        }
}

