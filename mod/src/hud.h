// BFME2 Smooth - size of the interface during a match.
//
// The interface is made of "films", drawn for a 4:3 screen of 1024x768 and stretched over whatever screen there is. So on
// a large wide screen everything is as big as on a small one, and a third too wide. Every piece of a film has a place and
// a size. We change those in memory, right after the game has read the film and before its film engine sees it. The engine
// uses the same numbers for drawing and for the mouse, so the two can't come apart. No file is changed.
#pragma once
#include <windows.h>
#include <string.h>

struct Hud
{
    float size = 1;                 // the round panel and the rest; 1 = all as in the original
    float bar = 0.95f;              // the build menu at the right edge
    float heroes = 0.9f;            // the icons of heroes and builders, next to the panel
    float shape = 1;                // across / down, so that round things are round
    float kx = 1, ky = 1;           // what the panel is made smaller by, across and down
    bool campaign = false;          // on the map of the War of the Ring: that one stays as it is
    unsigned pieces = 0, texts = 0; // changed in the last film
    float signalX = 0, signalY = 0; // where the layer with the signals on the minimap lies now

    static const DWORD kTextMark = 0x5A5, kHeroMark = 0x5A6;                    // see Texts
    static bool Marked(DWORD height) { return (height & 0xFFF) == kTextMark; }

    // acrossScale, downScale: how much the game stretches a film on this screen. The right shape is that of "down".
    void Measure(float acrossScale, float downScale)
    {
        bool sane = acrossScale > 0.2f && acrossScale < 20 && downScale > 0.2f && downScale < 20;
        shape = sane ? downScale / acrossScale : 1;
        if (shape > 1) shape = 1;                                               // narrower than 4:3: don't make it wider
        if (shape < 0.4f) shape = 0.4f;
        ky = size; kx = size * shape;
    }

    // Returns whether the film was one of ours and has been changed. film/table: the two files as read from the disk.
    bool Film(const char *name, BYTE *film, const BYTE *table)
    {
        pieces = texts = 0;
        if (size >= 1 || !name || !film || !table) return false;
        if (Is(name, "StrategicHUD")) { campaign = true; return false; }
        bool panel = Is(name, "Palantir");
        if (panel) campaign = false;
        mark = Is(name, "InGameHeroSelect") ? kHeroMark : kTextMark;
        if (!panel && mark != kHeroMark && !Is(name, "InGamePlanningMode") && !Is(name, "libInGameUI")) return false;
        data = film; end = Readable(film);
        if (Readable(table) < 32 || memcmp(table, "Apt constant file", 17)) return false;
        DWORD movie = *(const DWORD *)(table + 20);
        // 1 = only look, 2 = change. Nothing is changed unless all of it makes sense.
        for (int pass = 1; pass <= 2; pass++)
        {
            pieces = texts = 0;
            if (!Has(movie, 60) || At(movie) != 9 || At(movie + 4) != 0x09876543 || At(movie + 28) != 1024 || At(movie + 32) != 768) return false;
            if (!Texts(movie, pass == 2)) return false;
            if (panel && (!Pieces(movie, pass == 2) || pieces < 20)) return false;
        }
        return true;
    }

    // A place on the screen (as the game tells the film) becomes the place inside the smaller layer with the signals. The
    // film's script takes off the layer's own place afterwards, so that has to be added again.
    void Signal(float *x, float *y) const
    {
        if (campaign) return;
        *x = (*x - signalX) / kx + signalX;
        *y = (*y - signalY) / ky + signalY;
    }

private:
    BYTE *data = 0; DWORD end = 0, mark = kTextMark;

    DWORD &At(DWORD o) { return *(DWORD *)(data + o); }
    bool Has(DWORD o, DWORD n) const { return !(o & 3) && o < end && n <= end - o; }

    static bool Is(const char *name, const char *film)
    {
        for (const char *p = name; *p; p++) if (*p == '\\' || *p == '/') name = p + 1;
        size_t n = strlen(film);
        return !_strnicmp(name, film, n) && (!name[n] || name[n] == '.');
    }

    // How many bytes can be read from here on (at most 4 MB, the films are far smaller).
    static DWORD Readable(const BYTE *p)
    {
        const BYTE *q = p;
        MEMORY_BASIC_INFORMATION m;
        while (q - p < 0x400000 && VirtualQuery(q, &m, sizeof m) && m.State == MEM_COMMIT && !(m.Protect & (PAGE_NOACCESS | PAGE_GUARD)))
            q = (const BYTE *)m.BaseAddress + m.RegionSize;
        return q - p < 0x400000 ? (DWORD)(q - p) : 0x400000;
    }

    bool Name(DWORD o, const char *want) const
    {
        size_t n = strlen(want) + 1;
        return o && o < end && n <= end - o && !memcmp(data + o, want, n);
    }

    // The game makes the letters first and squeezes them into the box of the film then, which makes them soft. It should
    // make them in the right size instead. For that it has to know which texts are ours: the height of their letters gets
    // a mark in its last digits (14 becomes 14.0014).
    bool Texts(DWORD movie, bool change)
    {
        DWORD n = At(movie + 20), list = At(movie + 24);
        if (n > 5000 || !Has(list, n * 4)) return false;
        for (DWORD i = 0; i < n; i++)
        {
            DWORD c = At(list + 4 * i);
            if (!c) continue;                                                   // comes from another film
            if (!Has(c, 8) || At(c + 4) != 0x09876543) return false;
            if (At(c) != 2) continue;
            if (!Has(c, 40)) return false;
            float h = *(float *)&At(c + 36);
            if (!(h > 2 && h < 200)) return false;
            if (change) At(c + 36) = (At(c + 36) & ~0xFFFu) | mark;
            texts++;
        }
        return true;
    }

    // The pieces that lie directly on the screen. Everything else lies inside of them.
    bool Pieces(DWORD movie, bool change)
    {
        enum { kDepths = 1024 };
        enum { kPanel, kBar, kPlanning, kGlow, kHelp, kHelpOther, kSignals, kHeroes, kKinds };    // what the piece at this depth is
        static const char *const names[] = {"", "SideCommandBar", "planningModeUI", "ButtonFlashStage", "helpBox", "altHelpBoxLocation", "RadarPings", "HeroSelectUI"};
        static BYTE corner[kDepths];
        float helpX = 0, helpY = 0; unsigned known = 0;
        memset(corner, 0, sizeof corner);
        DWORD n = At(movie + 8), list = At(movie + 12);
        if (!n || n > 2000 || !Has(list, n * 8)) return false;
        for (DWORD f = 0; f < n; f++)
        {
            DWORD k = At(list + 8 * f), items = At(list + 8 * f + 4);
            if (!k) continue;
            if (k > 2000 || !Has(items, k * 4)) return false;
            for (DWORD j = 0; j < k; j++)
            {
                DWORD p = At(items + 4 * j);
                if (!Has(p, 4)) return false;
                if (At(p) != 3) continue;                                       // not "put this piece there"
                if (!Has(p, 64)) return false;
                DWORD flags = At(p + 4), depth = At(p + 8);
                if (depth >= kDepths) return false;
                if (flags & 2)                                                  // a new piece, not one that moves
                {
                    corner[depth] = kPanel;
                    if (flags & 32) for (int i = 1; i < kKinds; i++) if (Name(At(p + 52), names[i])) { corner[depth] = (BYTE)i; known |= 1u << i; }
                }
                if (!(flags & 4)) { if (flags & 2) return false; continue; }    // no place given (doesn't happen)
                float *m = (float *)&At(p + 16);
                for (int i = 0; i < 6; i++) if (!(m[i] > -5000 && m[i] < 5000)) return false;
                pieces++;
                if (!change) continue;
                // Most belong to the bottom left: the round panel and all around it. Right edge: the bar there. Top: the
                // planning mode. The glow around buttons can be anywhere, the game gives its place on the whole screen.
                int is = corner[depth];
                float ax = is == kBar ? 1024.0f : is == kPlanning ? 512.0f : 0, ay = is == kBar ? 361.3f : is == kPlanning || is == kGlow ? 0 : 768.0f;
                float y = is == kBar ? bar : is == kHeroes ? heroes : ky, x = y * shape, toX = ax;
                if (is == kHeroes) { ax = 354; toX = ax * kx; }                 // its left end stays as far from the panel as it was
                float wasX = m[4], wasY = m[5];
                m[0] *= x; m[2] *= x; m[4] = toX + (m[4] - ax) * x;
                m[1] *= y; m[3] *= y; m[5] = ay + (m[5] - ay) * y;
                // The help box stands above the icons of the heroes, so it has to move with them.
                if (is == kHelp) { if (heroes > ky) m[5] = ay + (wasY - ay) * heroes; helpX = m[4]; helpY = m[5]; }
                // Its other place: the film's script takes the distance, and moves the box by that inside of its own layer.
                if (is == kHelpOther) { m[4] = helpX + (m[4] - helpX) / kx; m[5] = helpY + (m[5] - helpY) / ky; }
                if (is == kSignals) { signalX = m[4]; signalY = m[5]; }
            }
        }
        return known == (1u << kKinds) - 2;                                     // all of them were there
    }
};
