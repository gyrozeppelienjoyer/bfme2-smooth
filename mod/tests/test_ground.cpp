// The sharper ground, with one of the game's ground tiles (or noise). Usage: test_ground [tile.tga out.tga]
#include "../src/ground.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <vector>
#include <string>
static int bad = 0;
static void Check(const char *what, bool ok) { printf("%-66s %s\n", what, ok ? "ok" : "WRONG"); if (!ok) bad++; }
static Ground g;
static std::vector<BYTE> lv[12];
static void Unpack(const BYTE *b, int n, std::vector<Pixel> &o)          // DXT1 back to pixels
{
    o.resize(n * n);
    for (int y = 0; y < n; y += 4) for (int x = 0; x < n; x += 4, b += 8)
    {
        WORD c[2] = {*(WORD *)b, *(WORD *)(b + 2)}; DWORD bits = *(DWORD *)(b + 4); int p[4][3];
        for (int i = 0; i < 2; i++) { p[i][0] = (c[i] & 31) * 255 / 31; p[i][1] = (c[i] >> 5 & 63) * 255 / 63; p[i][2] = (c[i] >> 11) * 255 / 31; }
        for (int k = 0; k < 3; k++) { p[2][k] = c[0] > c[1] ? (2 * p[0][k] + p[1][k]) / 3 : (p[0][k] + p[1][k]) / 2; p[3][k] = c[0] > c[1] ? (p[0][k] + 2 * p[1][k]) / 3 : 0; }
        for (int i = 0; i < 16 && y + i / 4 < n; i++) if (x + i % 4 < n) { int *q = p[bits >> (i * 2) & 3]; o[(y + i / 4) * n + x + i % 4] = q[0] | q[1] << 8 | q[2] << 16; }
    }
}
static double Error(const Pixel *a, const Pixel *b, int n) { double e = 0; for (int i = 0; i < n; i++) for (int k = 0; k < 24; k += 8) { double d = (double)(a[i] >> k & 255) - (b[i] >> k & 255); e += d * d; } return sqrt(e / n / 3); }
static bool Make(bool twice, int levels)
{
    return g.Make(twice, levels, [&](int l, BYTE **p, int *pitch) { int n = (twice ? 1024 : 512) >> l, w = n < 4 ? 1 : n / 4; lv[l].assign(w * w * 8, 0xCC); *p = lv[l].data(); *pitch = w * 8; return true; }, [](int) {});
}
int main(int argc, char **argv)
{
    int tw = 256, th = 256; std::vector<BYTE> tile(tw * th * 3);
    if (argc > 1) { FILE *f = fopen(argv[1], "rb"); if (!f) { puts("no such tile"); return 2; } BYTE h[18]; fread(h, 1, 18, f); tw = h[12] | h[13] << 8; th = h[14] | h[15] << 8; tile.resize(tw * th * 3); fread(tile.data(), 1, tile.size(), f); fclose(f); }
    else for (size_t i = 0; i < tile.size(); i++) tile[i] = (BYTE)(100 + rand() % 60);
    auto fill = [&](auto colour) { for (int y = 0; y < Ground::kIn; y++) for (int x = 0; x < Ground::kIn; x++) g.in[y * Ground::kIn + x] = colour(x - Ground::kRim, y - Ground::kRim) | 0xFF000000; };

    fill([](int, int) { return 0x406080u; }); Make(true, 11); std::vector<Pixel> o; Unpack(lv[0].data(), 1024, o); bool even = true;
    for (Pixel p : o) for (int k = 0; k < 24; k += 8) even &= abs((int)(p >> k & 255) - (int)(0x406080 >> k & 255)) <= 4;
    Check("one colour stays that colour", even);
    bool bright = true; for (unsigned c : {0u, 1u, 127u, 128u, 200u, 254u, 255u}) { fill([&](int, int) { return c * 0x10101; }); Make(true, 11); for (Pixel p : g.big) bright &= (p & 0xFFFFFF) == c * 0x10101; }
    fill([](int x, int y) { return ((x >> 2) + (y >> 2)) & 1 ? 0xFFFFFFu : 0u; }); Make(true, 11); int out = 0; for (Pixel p : g.big) for (int k = 0; k < 24; k += 8) out += (p >> k & 255) > 60 && (p >> k & 255) < 195;
    Check("black and white stay black and white", bright && out < 1024 * 1024);

    fill([](int x, int y) { return (unsigned)((x + 4) / 3 | ((y + 4) / 3) << 8); }); Make(true, 11); Unpack(lv[0].data(), 1024, o); double worst = 0;
    for (int y = 0; y < 1024; y++) for (int x = 0; x < 1024; x++) { double wx = ((x + .5) / 2 + 3.5) / 3, wy = ((1023 - y + .5) / 2 + 3.5) / 3; worst = max(worst, max(fabs((o[y * 1024 + x] & 255) - wx), fabs((o[y * 1024 + x] >> 8 & 255) - wy))); }
    printf("    largest error in a slope: %.1f of 255\n", worst);
    Check("right way round, nothing shifted", worst < 7);

    fill([&](int x, int y) { const BYTE *p = &tile[(((y % th) + th) % th * tw + ((x % tw) + tw) % tw) * 3]; return (unsigned)(p[0] | p[1] << 8 | p[2] << 16); });
    bool ok = Make(true, 11); std::vector<Pixel> big(g.big, g.big + 1024 * 1024), half(512 * 512), orig(512 * 512);
    for (int y = 0; y < 512; y++) for (int x = 0; x < 512; x++) orig[(511 - y) * 512 + x] = g.in[(y + 4) * Ground::kIn + x + 4];
    Unpack(lv[0].data(), 1024, o); double e0 = Error(o.data(), big.data(), 1024 * 1024); Ground::Halve(big.data(), 1024, half.data()); double e1 = Error(half.data(), orig.data(), 512 * 512);
    Unpack(lv[1].data(), 512, o); double e2 = Error(o.data(), orig.data(), 512 * 512);
    std::vector<Pixel> low(512 * 512); for (size_t i = 0; i < low.size(); i++) { unsigned p = orig[i]; low[i] = 0; for (int k = 0; k < 24; k += 8) low[i] |= (p >> k & 255) / 8 * 255 / 31 << k; }
    double grain = 0, mean[2] = {}; for (int y = 0; y < 512; y++) for (int x = 1; x < 512; x++) { double d = Error(&orig[y * 512 + x], &orig[y * 512 + x - 1], 1); grain += d * d; }
    grain = sqrt(grain / 512 / 511); for (int i = 0; i < 512 * 512; i++) { mean[0] += orig[i] >> 8 & 255; mean[1] += half[i] >> 8 & 255; }
    printf("    the tile's own pixel to pixel steps: %.1f; brightness %.2f, ours %.2f\n", grain, mean[0] / 262144, mean[1] / 262144);
    printf("    lost by compressing: %.2f (the game's 32 shades lose %.2f); made smaller again it differs from the original by %.2f\n", e0, Error(low.data(), orig.data(), 512 * 512), e1);
    Check("made smaller again it looks like the original", e1 < grain * 0.6 + 1 && ok && fabs(mean[0] - mean[1]) / 262144 < 1);
    Check("the next level is the original", e2 < grain * 0.4 + 2);
    bool all = true; for (int l = 0; l < 11; l++) { int n = 1024 >> l, w = n < 4 ? 1 : n / 4; all &= (int)lv[l].size() == w * w * 8 && memcmp(&lv[l][lv[l].size() - 8], "\xCC\xCC\xCC\xCC\xCC\xCC\xCC\xCC", 8); }
    Check("all 11 levels are filled", all);

    // two pieces next to each other must fit: the right edge of one and the left edge of the next
    std::vector<Pixel> first = big; fill([&](int x, int y) { x += 512; const BYTE *p = &tile[(((y % th) + th) % th * tw + ((x % tw) + tw) % tw) * 3]; return (unsigned)(p[0] | p[1] << 8 | p[2] << 16); });
    Make(true, 11); double seam = 0, inside = 0; for (int y = 0; y < 1024; y++) { seam += Error(&first[y * 1024 + 1023], &g.big[y * 1024], 1); inside += Error(&first[y * 1024 + 511], &first[y * 1024 + 512], 1); }
    printf("    step across the seam %.2f, same spot inside a piece %.2f\n", seam / 1024, inside / 1024);
    Check("no seam between two pieces", seam < inside * 1.3 + 1024);

    LARGE_INTEGER q, a, b; QueryPerformanceFrequency(&q); double least = 1e9; ULONG64 c0, c1, work = ~0ull;
    for (int i = 0; i < 200; i++)
    {
        QueryPerformanceCounter(&a); QueryProcessCycleTime(GetCurrentProcess(), &c0); Make(true, 11); QueryProcessCycleTime(GetCurrentProcess(), &c1); QueryPerformanceCounter(&b);
        least = min(least, (b.QuadPart - a.QuadPart) * 1000.0 / q.QuadPart); work = min(work, c1 - c0);
    }
    printf("    one piece takes %.2f ms (fastest of 200; %.1f million cycles on all cores together)\n", least, work / 1e6);
    Check("quick enough to do while scrolling (work, not time: other programs may be busy)", work < 75000000);
    if (argc > 2) { FILE *f = fopen(argv[2], "wb"); BYTE h[18] = {0, 0, 2}; h[13] = 4; h[15] = 4; h[16] = 32; h[17] = 0x28; fwrite(h, 1, 18, f); fwrite(big.data(), 4, big.size(), f); fclose(f);
        std::string n = argv[2]; n.insert(n.size() - 4, ".orig"); f = fopen(n.c_str(), "wb"); h[13] = 2; h[15] = 2; fwrite(h, 1, 18, f); fwrite(orig.data(), 4, orig.size(), f); fclose(f); }
    printf(bad ? "%d WRONG\n" : "all ok\n", bad); return bad != 0;
}
