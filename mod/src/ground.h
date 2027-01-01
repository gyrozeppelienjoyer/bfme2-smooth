// BFME2 Smooth - sharper ground. The game bakes the ground in pieces of 16x16 map squares, 32 pixels a square, with
// 32 shades per colour. This makes the same piece with 64 pixels a square and full colour, as a DXT1 texture with all
// its smaller levels. It runs while you scroll, so it has to be quick: SSE, and spread over the processor's cores.
// No game code in here, so it can be tested on its own.
#pragma once
#include <windows.h>
#include <tmmintrin.h>
#include <string.h>

typedef unsigned int Pixel;                         // B G R x

// Runs job(arg, 0..count-1) on several cores, and waits for it.
struct Together
{
    void (*job)(void *, int); void *arg; int count; volatile LONG next;
    void Run() { for (LONG i; (i = InterlockedIncrement(&next) - 1) < count;) job(arg, i); }
    static void CALLBACK Help(PTP_CALLBACK_INSTANCE, void *me, PTP_WORK) { ((Together *)me)->Run(); }
    static void Do(void (*job)(void *, int), void *arg, int count)
    {
        static int cores; if (!cores) { SYSTEM_INFO s; GetSystemInfo(&s); cores = s.dwNumberOfProcessors > 8 ? 8 : (int)s.dwNumberOfProcessors; }
        Together t = { job, arg, count, 0 };
        PTP_WORK w = cores > 1 && count > 1 ? CreateThreadpoolWork(Help, &t, 0) : 0;
        if (w) for (int i = 1; i < cores && i < count; i++) SubmitThreadpoolWork(w);
        t.Run();
        if (w) { WaitForThreadpoolWorkCallbacks(w, FALSE); CloseThreadpoolWork(w); }
    }
};

// One 4x4 block. p: its first pixel, stride: pixels from row to row. The two end colours are the corners of the block's colour range, on the diagonal the
// colours really lie along.
static inline void Dxt1Block(const Pixel *p, int stride, BYTE *out)
{
    const __m128i zero = _mm_setzero_si128();
    __m128i r[4], mn, mx;
    for (int i = 0; i < 4; i++) r[i] = _mm_loadu_si128((const __m128i *)(p + i * stride));
    mn = _mm_min_epu8(_mm_min_epu8(r[0], r[1]), _mm_min_epu8(r[2], r[3])); mx = _mm_max_epu8(_mm_max_epu8(r[0], r[1]), _mm_max_epu8(r[2], r[3]));
    mn = _mm_min_epu8(mn, _mm_shuffle_epi32(mn, 0x4E)); mn = _mm_min_epu8(mn, _mm_shuffle_epi32(mn, 0xB1));
    mx = _mm_max_epu8(mx, _mm_shuffle_epi32(mx, 0x4E)); mx = _mm_max_epu8(mx, _mm_shuffle_epi32(mx, 0xB1));
    __m128i lo = _mm_unpacklo_epi8(mn, zero), hi = _mm_unpacklo_epi8(mx, zero), mid = _mm_srli_epi16(_mm_add_epi16(lo, hi), 1);
    // do blue and red rise together with green?
    __m128i cov = zero; mid = _mm_unpacklo_epi64(mid, mid);
    for (int i = 0; i < 4; i++)
        for (int h = 0; h < 2; h++)
        {
            __m128i d = _mm_sub_epi16(h ? _mm_unpackhi_epi8(r[i], zero) : _mm_unpacklo_epi8(r[i], zero), mid);
            __m128i g = _mm_shufflehi_epi16(_mm_shufflelo_epi16(d, 0x55), 0x55);
            cov = _mm_add_epi32(cov, _mm_add_epi32(_mm_unpacklo_epi16(_mm_mullo_epi16(d, g), _mm_mulhi_epi16(d, g)), _mm_unpackhi_epi16(_mm_mullo_epi16(d, g), _mm_mulhi_epi16(d, g))));
        }
    int c[4]; _mm_storeu_si128((__m128i *)c, cov);
    __m128i inset = _mm_srli_epi16(_mm_sub_epi16(hi, lo), 4); lo = _mm_add_epi16(lo, inset); hi = _mm_sub_epi16(hi, inset);
    short l[8], h[8]; _mm_storeu_si128((__m128i *)l, lo); _mm_storeu_si128((__m128i *)h, hi);
    if (c[0] < 0) { short t = l[0]; l[0] = h[0]; h[0] = t; }
    if (c[2] < 0) { short t = l[2]; l[2] = h[2]; h[2] = t; }
    auto five = [](int v) { return (v * 31 + 127) / 255; }; auto six = [](int v) { return (v * 63 + 127) / 255; };
    unsigned a = five(h[2]) << 11 | six(h[1]) << 5 | five(h[0]), b = five(l[2]) << 11 | six(l[1]) << 5 | five(l[0]);
    if (a < b) { unsigned t = a; a = b; b = t; }
    *(WORD *)out = (WORD)a; *(WORD *)(out + 2) = (WORD)b;
    if (a == b) { *(DWORD *)(out + 4) = 0; return; }
    auto open = [](unsigned v, short *o) { int r5 = v >> 11, g6 = v >> 5 & 63, b5 = v & 31; o[0] = (short)(b5 << 3 | b5 >> 2); o[1] = (short)(g6 << 2 | g6 >> 4); o[2] = (short)(r5 << 3 | r5 >> 2); };
    short A[3], B[3]; open(a, A); open(b, B);
    // where between the two colours is each pixel?
    int d0 = A[0] - B[0], d1 = A[1] - B[1], d2 = A[2] - B[2], len = d0 * d0 + d1 * d1 + d2 * d2, base = B[0] * d0 + B[1] * d1 + B[2] * d2;
    __m128i axis = _mm_set_epi16(0, (short)d2, (short)d1, (short)d0, 0, (short)d2, (short)d1, (short)d0);
    __m128i t1 = _mm_set1_epi32(base + len / 6), t2 = _mm_set1_epi32(base + len / 2), t3 = _mm_set1_epi32(base + len * 5 / 6);
    DWORD bits = 0;
    for (int i = 0; i < 4; i++)
    {
        __m128i e = _mm_madd_epi16(_mm_unpacklo_epi8(r[i], zero), axis), f = _mm_madd_epi16(_mm_unpackhi_epi8(r[i], zero), axis);
        __m128i s = _mm_add_epi32(_mm_castps_si128(_mm_shuffle_ps(_mm_castsi128_ps(e), _mm_castsi128_ps(f), 0x88)), _mm_castps_si128(_mm_shuffle_ps(_mm_castsi128_ps(e), _mm_castsi128_ps(f), 0xDD)));
        int g1 = _mm_movemask_ps(_mm_castsi128_ps(_mm_cmpgt_epi32(s, t1))), g2 = _mm_movemask_ps(_mm_castsi128_ps(_mm_cmpgt_epi32(s, t2))), g3 = _mm_movemask_ps(_mm_castsi128_ps(_mm_cmpgt_epi32(s, t3)));
        for (int k = 0; k < 4; k++)
        {
            int n = (g1 >> k & 1) + (g2 >> k & 1) + (g3 >> k & 1);              // 0 = second colour .. 3 = first
            bits |= (DWORD)(n == 0 ? 1 : n == 1 ? 3 : n == 2 ? 2 : 0) << ((i * 4 + k) * 2);
        }
    }
    *(DWORD *)(out + 4) = bits;
}

struct Ground
{
    static const int kSquare = 32, kSquares = 16, kSize = kSquare * kSquares, kRim = 4, kIn = kSize + 2 * kRim;

    __declspec(align(16)) Pixel in[kIn * kIn];                  // the piece and a rim of what lies around it
    __declspec(align(16)) Pixel sharp[kIn * kIn];
    __declspec(align(16)) Pixel big[4 * kSize * kSize];
    __declspec(align(16)) Pixel small_[2][kSize * kSize];

    Pixel *Square(int x, int y) { return in + (kRim + y * kSquare) * kIn + kRim + x * kSquare; }

    // A little sharper before enlarging. What goes too far gets cut off afterwards.
    static void SharpenRow(void *me, int band)
    {
        Ground &g = *(Ground *)me; const __m128i zero = _mm_setzero_si128();
        for (int y = band * 32; y < (band + 1) * 32 && y < kIn; y++)
        {
            const Pixel *s = g.in + y * kIn, *u = y ? s - kIn : s, *d = y < kIn - 1 ? s + kIn : s; Pixel *o = g.sharp + y * kIn;
            o[0] = s[0]; o[kIn - 1] = s[kIn - 1];
            for (int x = 1; x < kIn - 1; x += 2)
            {
                auto load = [&](const Pixel *p) { return _mm_unpacklo_epi8(_mm_loadl_epi64((const __m128i *)p), zero); };
                if (x == kIn - 2) x--;
                __m128i c = load(s + x), sum = _mm_add_epi16(_mm_add_epi16(load(s + x - 1), load(s + x + 1)), _mm_add_epi16(load(u + x), load(d + x)));
                __m128i v = _mm_sub_epi16(_mm_slli_epi16(c, 2), sum); v = _mm_add_epi16(c, _mm_srai_epi16(_mm_add_epi16(v, _mm_slli_epi16(v, 1)), 5));  // + 3/8 of (pixel - average)
                _mm_storel_epi64((__m128i *)(o + x), _mm_packus_epi16(v, v));
            }
        }
    }

    // Twice the size: six neighbours each way, never brighter or darker than the four pixels around the spot.
    static void EnlargeRows(void *me, int band)
    {
        Ground &g = *(Ground *)me; const __m128i zero = _mm_setzero_si128();
        static const short k[2][6] = { { 2, -8, 57, 17, -5, 1 }, { 1, -5, 17, 57, -8, 2 } };                    // of 64, a quarter pixel either way
        for (int y = band * 16; y < (band + 1) * 16; y++)
            for (int half = 0; half < 2; half++)
            {
                // half 0: a quarter above the middle of pixel y, half 1: a quarter below
                int iy = kRim + y + (half ? 0 : -1); const short *w = k[half ? 0 : 1];
                __declspec(align(16)) short mid[kIn * 4 + 8];
                for (int x = 0; x < kIn; x += 2)
                {
                    __m128i v = zero;
                    for (int t = 0; t < 6; t++)
                    {
                        const Pixel *p = g.sharp + (iy - 2 + t) * kIn + x;
                        v = _mm_add_epi16(v, _mm_mullo_epi16(_mm_unpacklo_epi8(_mm_loadl_epi64((const __m128i *)p), zero), _mm_set1_epi16(w[t])));
                    }
                    _mm_store_si128((__m128i *)(mid + x * 4), _mm_srai_epi16(_mm_add_epi16(v, _mm_set1_epi16(16 - 128 * 64)), 5));    // 2 x (brightness - 128)
                }
                const Pixel *a = g.in + iy * kIn, *b = a + kIn;
                Pixel *o = g.big + (2 * (kSize - 1 - y) + (half ? 0 : 1)) * 2 * kSize;                                // the game's pieces are upside down
                for (int x = 0; x < kSize; x++)
                {
                    __m128i left = zero, right = zero;
                    for (int t = 0; t < 6; t++)
                    {
                        // left uses pixels x-3..x+2, right x-2..x+3
                        left = _mm_add_epi16(left, _mm_mullo_epi16(_mm_loadl_epi64((const __m128i *)(mid + (kRim + x - 3 + t) * 4)), _mm_set1_epi16(k[1][t])));
                        right = _mm_add_epi16(right, _mm_mullo_epi16(_mm_loadl_epi64((const __m128i *)(mid + (kRim + x - 2 + t) * 4)), _mm_set1_epi16(k[0][t])));
                    }
                    __m128i v = _mm_unpacklo_epi64(left, right); v = _mm_add_epi16(_mm_srai_epi16(_mm_add_epi16(v, _mm_set1_epi16(64)), 7), _mm_set1_epi16(128)); v = _mm_packus_epi16(v, v);
                    // the pixels around: left uses x-1, x; right uses x, x+1
                    __m128i p = _mm_loadl_epi64((const __m128i *)(a + kRim + x - 1)), q = _mm_loadl_epi64((const __m128i *)(b + kRim + x - 1)), p2 = _mm_loadl_epi64((const __m128i *)(a + kRim + x)), q2 = _mm_loadl_epi64((const __m128i *)(b + kRim + x));
                    __m128i l1 = _mm_min_epu8(p, q), h1 = _mm_max_epu8(p, q), l2 = _mm_min_epu8(p2, q2), h2 = _mm_max_epu8(p2, q2);
                    __m128i lo = _mm_min_epu8(_mm_unpacklo_epi32(l1, l2), _mm_unpacklo_epi32(_mm_srli_epi64(l1, 32), _mm_srli_epi64(l2, 32)));
                    __m128i hi = _mm_max_epu8(_mm_unpacklo_epi32(h1, h2), _mm_unpacklo_epi32(_mm_srli_epi64(h1, 32), _mm_srli_epi64(h2, 32)));
                    _mm_storel_epi64((__m128i *)(o + x * 2), _mm_min_epu8(_mm_max_epu8(v, lo), hi));
                }
            }
    }

    struct Pack { const Pixel *from; int size; BYTE *to; int pitch; };
    static void PackRow(void *me, int band)
    {
        Pack &k = *(Pack *)me; int rows = k.size / 4; if (rows < 1) rows = 1;
        for (int y = band * 8; y < (band + 1) * 8 && y < rows; y++)
            for (int x = 0; x < (k.size < 4 ? 1 : k.size / 4); x++)
            {
                if (k.size >= 4) { Dxt1Block(k.from + y * 4 * k.size + x * 4, k.size, k.to + y * k.pitch + x * 8); continue; }
                Pixel p[16];
                for (int i = 0; i < 16; i++) p[i] = k.from[((y * 4 + i / 4) % k.size) * k.size + (x * 4 + i % 4) % k.size];
                Dxt1Block(p, 4, k.to + y * k.pitch + x * 8);
            }
    }
    static void Compress(const Pixel *from, int size, BYTE *to, int pitch)
    {
        Pack k = { from, size, to, pitch }; int rows = size / 4; if (rows < 1) rows = 1;
        Together::Do(PackRow, &k, (rows + 7) / 8);
    }
    static void Halve(const Pixel *s, int n, Pixel *o)          // n: size of s
    {
        for (int y = 0; y < n / 2; y++) for (int x = 0; x < n / 2; x++)
        {
            const Pixel *a = s + y * 2 * n + x * 2, *b = a + n;
            unsigned rb = (a[0] & 0xFF00FF) + (a[1] & 0xFF00FF) + (b[0] & 0xFF00FF) + (b[1] & 0xFF00FF) + 0x20002, g = (a[0] >> 8 & 255) + (a[1] >> 8 & 255) + (b[0] >> 8 & 255) + (b[1] >> 8 & 255) + 2;
            o[y * (n / 2) + x] = (rb >> 2 & 0xFF00FF) | (g >> 2) << 8 | 0xFF000000;
        }
    }

    // Before: `in` is filled. lock(level, &bits, &pitch) gives the memory of a level, unlock(level) hands it back.
    // twice: level 0 has 64 pixels a square, otherwise 32.
    template <class Lock, class Unlock> bool Make(bool twice, int levels, Lock lock, Unlock unlock)
    {
        BYTE *to; int pitch, level = 0;
        if (twice)
        {
            Together::Do(SharpenRow, this, (kIn + 31) / 32);
            Together::Do(EnlargeRows, this, kSize / 16);
            if (!lock(level, &to, &pitch)) return false;
            Compress(big, kSize * 2, to, pitch); unlock(level++);
        }
        Pixel *now = small_[0], *then = small_[1];
        for (int y = 0; y < kSize; y++) memcpy(now + (kSize - 1 - y) * kSize, in + (kRim + y) * kIn + kRim, kSize * 4);      // the original, as it is
        for (int size = kSize; level < levels && size; size /= 2, level++)
        {
            if (!lock(level, &to, &pitch)) return false;
            Compress(now, size, to, pitch); unlock(level);
            if (size > 1) { Halve(now, size, then); Pixel *t = now; now = then; then = t; }
        }
        return true;
    }
};
