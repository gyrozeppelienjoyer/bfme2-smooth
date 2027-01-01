// Draws sample text the way the game does, before and after sharpening. Usage: test_text <font file> <face> <out.bmp>
#include <windows.h>
#include <stdio.h>
#include <vector>
#include "../src/sharptext.h"

struct Canvas { int w, h; std::vector<BYTE> p; };
static HDC dc; static BYTE *bits; static const int N = 1024;

// one letter like the game: drawn at 4x size, top 4 bits of each sample, 4x4 blocks summed
static std::vector<WORD> Letter(wchar_t ch, int *w, int *h)
{
    SIZE s; GetTextExtentPoint32W(dc, &ch, 1, &s);
    *w = (s.cx + 3) / 4; *h = (s.cy + 3) / 4;
    RECT r = {0, 0, N, N};
    ExtTextOutW(dc, 0, 0, ETO_OPAQUE, &r, &ch, 1, 0); GdiFlush();
    std::vector<WORD> px(*w * *h);
    for (int y = 0; y < *h; y++) for (int x = 0; x < *w; x++)
    {
        int sum = 0;
        for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++)
            if (x * 4 + i < s.cx && y * 4 + j < s.cy) sum += bits[(y * 4 + j) * N * 3 + (x * 4 + i) * 3] >> 4;
        px[y * *w + x] = (WORD)sum;
    }
    return px;
}

static void Line(Canvas &c, const wchar_t *t, int x, int y, SharpText *sharp)
{
    for (; *t; t++)
    {
        int w, h; auto px = Letter(*t, &w, &h);
        if (sharp) sharp->Letter(px.data(), w, h, 240);
        else for (auto &p : px) p = (WORD)(((p + 8) / 16) << 12 | 0xFFF);
        for (int j = 0; j < h; j++) for (int i = 0; i < w; i++)
        {
            int a = px[j * w + i] >> 12;
            if (x + i < 0 || x + i >= c.w || y + j < 0 || y + j >= c.h) continue;
            BYTE *d = &c.p[((y + j) * c.w + x + i) * 3];
            static const int ink[3] = {150, 215, 240};       // the game's pale gold, BGR
            for (int k = 0; k < 3; k++) d[k] = (BYTE)((d[k] * (15 - a) + ink[k] * a + 7) / 15);
        }
        x += w;
    }
}

int wmain(int argc, wchar_t **argv)
{
    if (argc < 4) return 2;
    if (*argv[1]) printf("fonts loaded: %d\n", AddFontResourceExW(argv[1], FR_PRIVATE, 0));
    BITMAPINFO bi = {}; bi.bmiHeader = {sizeof(BITMAPINFOHEADER), N, -N, 1, 24, BI_RGB};
    dc = CreateCompatibleDC(0);
    HBITMAP bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&bits, 0, 0);
    SelectObject(dc, bm); SetBkColor(dc, 0); SetTextColor(dc, RGB(255, 255, 255));
    struct { float edge, contrast; } look[] = {{0, 0}, {0.6f, 1.0f}, {0.9f, 1.25f}, {1.4f, 1.5f}};
    int sizes[] = {16, 20, 26, 34};
    Canvas c; c.w = 760; c.h = 4 * (22 + 28 + 36 + 48) + 20; c.p.resize(c.w * c.h * 3);
    for (size_t i = 0; i < c.p.size(); i += 3) { c.p[i] = 38; c.p[i + 1] = 30; c.p[i + 2] = 26; }
    int y = 6;
    for (int s : sizes) for (auto &l : look)
    {
        HFONT f = CreateFontW(-s * 4, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, argv[2]);
        SelectObject(dc, f);
        wchar_t face[64]; GetTextFaceW(dc, 64, face);
        if (&l == look && s == sizes[0]) wprintf(L"face used: %s\n", face);
        SharpText t; t.edge = l.edge; t.contrast = l.contrast;
        Line(c, L"Skirmish  Load Game  Men of the West  1250", 8, y, l.contrast ? &t : 0);
        SelectObject(dc, GetStockObject(SYSTEM_FONT)); DeleteObject(f);
        y += s + (s + 14) / 4 + 1;
    }
    BITMAPFILEHEADER fh = {0x4D42}; BITMAPINFOHEADER ih = {sizeof ih, c.w, -c.h, 1, 24};
    int pitch = (c.w * 3 + 3) & ~3; fh.bfOffBits = sizeof fh + sizeof ih; fh.bfSize = fh.bfOffBits + pitch * c.h;
    FILE *o = _wfopen(argv[3], L"wb"); fwrite(&fh, sizeof fh, 1, o); fwrite(&ih, sizeof ih, 1, o);
    std::vector<BYTE> row(pitch);
    for (int j = 0; j < c.h; j++) { memcpy(row.data(), &c.p[j * c.w * 3], c.w * 3); fwrite(row.data(), pitch, 1, o); }
    fclose(o);
    return 0;
}
