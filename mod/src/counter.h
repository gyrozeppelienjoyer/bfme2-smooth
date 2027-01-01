// BFME2 Smooth - frame rate counter in the top right corner.
// It fills small rectangles straight into the finished picture. That needs no fonts or textures and
// doesn't touch any of the game's drawing settings.
#pragma once
#include <d3d9.h>

class FpsCounter
{
    double since = -1;
    unsigned frames = 0;
    int shown = -1;                                 // -1 = nothing measured yet

    // 5x7 dots per character, one byte per row, leftmost dot = 16
    static const BYTE *Glyph(char c)
    {
        static const BYTE digits[10][7] = {
            {14,17,19,21,25,17,14}, {4,12,4,4,4,4,14},   {14,17,1,2,4,8,31},    {31,2,4,2,1,17,14},  {2,6,10,18,31,2,2},
            {31,16,30,1,1,17,14},   {6,8,16,30,17,17,14},{31,1,2,4,8,8,8},      {14,17,17,14,17,17,14}, {14,17,17,15,1,2,12} };
        static const BYTE f[7] = {31,16,16,30,16,16,16}, p[7] = {30,17,17,30,16,16,16}, s[7] = {15,16,16,14,1,1,30};
        return c >= '0' && c <= '9' ? digits[c - '0'] : c == 'F' ? f : c == 'P' ? p : c == 'S' ? s : 0;
    }

public:
    int Shown() const { return shown; }

    // Count one frame. The number is the average over the last half second.
    void Count(double now)
    {
        if (since < 0) { since = now; return; }
        frames++;
        double ms = now - since;
        if (ms < 500) return;
        shown = (int)(frames * 1000.0 / ms + 0.5);
        if (shown > 999) shown = 999;
        since = now;
        frames = 0;
    }

    // Returns the first error, or D3D_OK.
    HRESULT Draw(IDirect3DDevice9 *device) const
    {
        if (shown < 0) return D3D_OK;
        IDirect3DSurface9 *back = 0;
        HRESULT hr = device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back);
        if (FAILED(hr)) return hr;
        D3DSURFACE_DESC d;
        hr = back->GetDesc(&d);

        char text[16];
        int n = wsprintfA(text, "%d FPS", shown);
        int dot = (int)d.Height / 480; if (dot < 1) dot = 1;
        int w = (n * 6 - 1) * dot, h = 7 * dot, pad = 2 * dot;
        int x0 = (int)d.Width - w - pad - 4 * dot, y0 = pad + 4 * dot;

        RECT box = { x0 - pad, y0 - pad, x0 + w + pad, y0 + h + pad };
        if (SUCCEEDED(hr) && box.left >= 0 && box.bottom <= (LONG)d.Height)
        {
            hr = device->ColorFill(back, &box, D3DCOLOR_XRGB(16, 16, 16));
            for (int i = 0; i < n && SUCCEEDED(hr); i++)
            {
                const BYTE *g = Glyph(text[i]);
                if (!g) continue;
                for (int row = 0; row < 7; row++)
                    for (int a = 0; a < 5; a++)
                    {
                        if (!(g[row] & (16 >> a))) continue;
                        int b = a; while (b < 5 && (g[row] & (16 >> b))) b++;
                        int x = x0 + i * 6 * dot, y = y0 + row * dot;
                        RECT r = { x + a * dot, y, x + b * dot, y + dot };
                        HRESULT e = device->ColorFill(back, &r, D3DCOLOR_XRGB(255, 220, 90));
                        if (FAILED(e)) hr = e;
                        a = b;
                    }
            }
        }
        back->Release();
        return hr;
    }
};
