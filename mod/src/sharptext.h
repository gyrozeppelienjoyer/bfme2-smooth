// BFME2 Smooth - crisper letters.
// The game draws every letter 4 times too big and averages each 4x4 block into one pixel. That is smooth but
// soft. We take the same averages, sharpen them and give the edges more contrast. Size and spacing stay the same.
#pragma once
#include <windows.h>

struct SharpText
{
    float edge = 0.9f;              // how much a pixel is pushed away from its neighbours
    float contrast = 1.25f;         // 1 = none
    unsigned letters = 0;

    // px: w*h pixels, each holding its block's sum (0..full). They become the game's format: 4 bits alpha, white.
    void Letter(WORD *px, int w, int h, int full)
    {
        static float in[256 * 256];
        if (w <= 0 || h <= 0 || full <= 0) return;
        letters++;
        bool fits = w <= 256 && h <= 256;
        if (fits) for (int i = 0; i < w * h; i++) in[i] = (float)px[i] / full;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
            {
                int i = y * w + x;
                float v;
                if (fits)
                {
                    float c = in[i];
                    float l = x ? in[i - 1] : 0, r = x + 1 < w ? in[i + 1] : 0, u = y ? in[i - w] : 0, d = y + 1 < h ? in[i + w] : 0;
                    v = c + edge * (c - (l + r + u + d) * 0.25f);
                    // never stronger than the strongest pixel around it: no halos, thin lines keep their shade
                    float top = max(c, max(max(l, r), max(u, d)));
                    v = (v - 0.5f) * contrast + 0.5f;
                    if (v > top) v = top;
                    if (c <= 0) v = 0;
                }
                else v = (float)px[i] / full;
                int a = (int)(v * 15 + 0.5f);
                px[i] = (WORD)((a < 0 ? 0 : a > 15 ? 15 : a) << 12 | 0x0FFF);
            }
    }
};
