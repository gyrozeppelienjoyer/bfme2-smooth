// Tests the smaller interface: test_hud [folder with Palantir.apt and Palantir.const, taken from the game]
#include "../src/patch.cpp"
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <vector>
#include <string>
#include <map>

static int bad;
static void Check(const char *what, bool ok) { printf("%-70s %s\n", what, ok ? "ok" : "WRONG"); if (!ok) bad++; }
static char g_said[400]; static void Said(const char *f, ...) { va_list a; va_start(a, f); vsprintf(g_said, f, a); va_end(a); }
static bool Near(float a, float b) { return fabsf(a - b) < 0.02f; }

typedef std::vector<BYTE> Bytes;
static Bytes Load(const std::string &p) { Bytes b; if (FILE *f = fopen(p.c_str(), "rb")) { int c; while ((c = fgetc(f)) != EOF) b.push_back((BYTE)c); fclose(f); } return b; }
static DWORD D(const Bytes &b, DWORD o) { DWORD v; memcpy(&v, &b[o], 4); return v; }
static float F(const Bytes &b, DWORD o) { float v; memcpy(&v, &b[o], 4); return v; }

static void TestFilm(const std::string &dir)
{
    Bytes was = Load(dir + "\\Palantir.apt"), table = Load(dir + "\\Palantir.const");
    if (was.empty() || table.empty()) { printf("film not found\n"); bad++; return; }
    Hud h; h.size = 0.7f; h.Measure(2.5f, 1.875f);
    Check("shape: 2560x1440 is made narrower by a quarter", Near(h.ky, 0.7f) && Near(h.kx, 0.525f));
    Bytes now = was; bool ok = h.Film("Palantir", now.data(), table.data());
    printf("    %u pieces, %u texts\n", h.pieces, h.texts);
    Check("film: the real one is understood", ok && h.pieces > 30 && h.texts == 20);
    DWORD movie = D(table, 20), frames = D(was, movie + 12); int moved = 0, wrong = 0, others = 0;
    struct Pos { float x, y, nx, ny, sx, sy; }; std::map<std::string, Pos> pos; bool glow = false;
    std::vector<bool> may(was.size());
    for (DWORD f = 0; f < D(was, movie + 8); f++)
        for (DWORD j = 0; j < D(was, frames + 8 * f); j++)
        {
            DWORD p = D(was, D(was, frames + 8 * f + 4) + 4 * j);
            if (D(was, p) != 3 || !(D(was, p + 4) & 4)) continue;
            for (int i = 0; i < 24; i++) may[p + 16 + i] = true;
            std::string name = D(was, p + 4) & 32 ? (const char *)&was[D(was, p + 52)] : "";
            pos[name] = {F(was, p + 32), F(was, p + 36), F(now, p + 32), F(now, p + 36), F(now, p + 16), F(now, p + 28)};
            if (name == "altHelpBoxLocation") { moved++; continue; }
            if (name == "ButtonFlashStage") { moved++; glow = F(now, p + 32) == 0 && F(now, p + 36) == 0 && Near(F(now, p + 16), h.kx); continue; }
            if (name == "HeroSelectUI" || name == "helpBox") { moved++; continue; }
            float kx = name == "SideCommandBar" ? h.bar * 0.75f : h.kx, ky = name == "SideCommandBar" ? h.bar : h.ky;
            float ax = name == "SideCommandBar" ? 1024.0f : name == "planningModeUI" ? 512.0f : 0, ay = name == "SideCommandBar" ? 361.3f : name == "planningModeUI" ? 0 : 768.0f;
            bool fits = Near(F(now, p + 16), F(was, p + 16) * kx) && Near(F(now, p + 28), F(was, p + 28) * ky)
                && Near(F(now, p + 32), ax + (F(was, p + 32) - ax) * kx) && Near(F(now, p + 36), ay + (F(was, p + 36) - ay) * ky);
            moved++; if (!fits) { wrong++; printf("    %s\n", name.c_str()); }
            if (name == "PalantirFrame" || name == "HeroSelectUI" || name == "helpBox" || name == "SideCommandBar" || name == "planningModeUI")
                printf("    %-15s was at %4.0f,%4.0f, now at %4.0f,%4.0f on a screen of 2560x1440\n", name.c_str(), F(was, p + 32) * 2.5f, F(was, p + 36) * 1.875f, F(now, p + 32) * 2.5f, F(now, p + 36) * 1.875f);
        }
    Check("glow: its layer starts at the corner of the screen", glow);
    // what the film's script does: box._x = alt._x - help._x, inside the help box
    Pos alt = pos["altHelpBoxLocation"], box = pos["helpBox"];
    float ox = box.nx + (alt.nx - box.nx) * h.kx, oy = box.ny + (alt.ny - box.ny) * h.ky;
    printf("    help box at its other place: %.0f,%.0f, before %.0f,%.0f\n", ox * 2.5f, oy * 1.875f, alt.x * 2.5f, alt.y * 1.875f);
    Pos hero = pos["HeroSelectUI"], frame = pos["PalantirFrame"], bar = pos["SideCommandBar"];
    Check("sizes: the panel stays at 70%", Near(frame.sx, 0.525f) && Near(frame.sy, 0.7f));
    Check("sizes: build menu 95%, heroes 90%", Near(bar.sx, 0.7125f) && Near(bar.sy, 0.95f) && Near(hero.sx, 0.675f) && Near(hero.sy, 0.9f));
    float right = bar.nx + 1024 * bar.sx, top = bar.ny + 108 * bar.sy, bottom = bar.ny + 660 * bar.sy;
    printf("    build menu: right edge at %.0f, from %.0f to %.0f; one button %.0f pixels\n", right * 2.5f, top * 1.875f, bottom * 1.875f, 46 * bar.sy * 1.875f);
    Check("build menu: at the right edge and inside the screen", Near(right, 1024) && top > 0 && bottom < 768);
    // left end of the icons (21 left of their middle), right end of the panel's button ring nearby (350 in the film)
    float left = hero.nx - 21 * hero.sx, ring = 350 * h.kx, iconTop = hero.ny - 70 * hero.sy, iconBottom = hero.ny + 60 * hero.sy;
    printf("    heroes: from %.0f, panel ends at %.0f; icon %.0f pixels; 9 of them end at %.0f; lower end at %.0f\n", left * 2.5f, ring * 2.5f, 56 * hero.sy * 1.875f, (hero.nx + 654 * hero.sx) * 2.5f, iconBottom * 1.875f);
    Check("heroes: next to the panel, don't touch it, inside the screen", left > ring && left - ring < 10 && iconBottom < 768);
    Check("help box: above both rows of heroes", box.ny + 8 * h.ky < iconTop && Near(box.nx, box.x * h.kx));
    Check("help box: its other place shrinks like the rest", Near(ox, alt.x * h.kx) && Near(oy, 768 + (alt.y - 768) * h.ky));
    // a signal in the middle of the minimap: the game gives its place on the screen, the script takes off both layers
    Pos r = pos["RadarPings"]; float stage[2] = {114, 104}, sx = r.nx + 120 * h.kx, sy = r.ny + 90 * h.ky, px = sx, py = sy;
    h.Signal(&px, &py); px -= stage[0] + r.nx; py -= stage[1] + r.ny;
    Check("signal: shown where the game wants it", Near(r.nx + (stage[0] + px) * h.kx, sx) && Near(r.ny + (stage[1] + py) * h.ky, sy) && Near(h.signalX, r.nx));
    Check("film: every piece goes toward its own corner", moved == (int)h.pieces && !wrong);
    for (DWORD i = 0; i < D(was, movie + 20); i++) { DWORD c = D(was, D(was, movie + 24) + 4 * i); if (c && D(was, c) == 2) { for (int k = 0; k < 4; k++) may[c + 36 + k] = true; if (!Hud::Marked(D(now, c + 36)) || !Near(F(now, c + 36), F(was, c + 36))) others++; } }
    Check("film: texts are marked, their size is the same", !others);
    for (size_t i = 0; i < was.size(); i++) if (was[i] != now[i] && !may[i]) others++;
    Check("film: nothing else is touched", !others);

    Bytes again = was; Hud full; full.size = 1; full.Measure(2.5f, 1.875f);
    Check("film: at 100% nothing is changed", !full.Film("Palantir", again.data(), table.data()) && again == was);
    Check("film: others are left alone", !h.Film("MainMenu", again.data(), table.data()) && !h.Film("PalantirExport", again.data(), table.data()) && again == was);
    Check("film: with folder and ending, too", h.Film("Apt\\palantir.swf", again.data(), table.data()) && again == now);
    // broken ones: every pointer and count in turn. It may be refused or accepted, but it must not crash or be changed by halves.
    int refused = 0, halves = 0;
    for (DWORD o = movie; o < movie + 60; o += 4)
        for (DWORD v : {0xFFFFFFFFu, 0x7FFFFFFCu, 0x003FFFF0u, 3u})
        {
            Bytes b = was; memcpy(&b[o], &v, 4); Bytes c = b;
            if (!h.Film("Palantir", b.data(), table.data())) { refused++; halves += b != c; }
        }
    printf("    %d broken films refused\n", refused);
    Check("film: a broken one is refused and stays as it is", refused > 20 && !halves);
    Bytes cut(table.begin(), table.end()); cut[0] = 'X'; Bytes b = was;
    Check("film: a strange table is refused", !h.Film("Palantir", b.data(), cut.data()) && b == was);
    h.campaign = false; h.Film("StrategicHUD", b.data(), table.data()); bool camp = h.campaign; h.Film("Palantir", b.data(), table.data());
    Check("film: map of the War of the Ring, and back to a battle", camp && !h.campaign);
    if (FILE *f = fopen((dir + "\\Palantir.new").c_str(), "wb")) { fwrite(now.data(), 1, now.size(), f); fclose(f); }
}

// ---- the places in the game's code ----
static void *g_a[4]; static int g_times;
static void __cdecl GameFilmReady(void *a, void *b, void *c, void *d) { g_a[0] = a; g_a[1] = b; g_a[2] = c; g_a[3] = d; g_times++; }
static float g_scaleNow[4] = {2.5f, 1.875f, 0.4f, 0.533333f}, g_plain[6] = {0.525f, 0, 0, 0.7f, 100, 200}, g_scaled[6] = {9, 9, 9, 9, 9, 9};

static void Made(BYTE *text, BYTE *say, float *x, float *y, float *keep)
{
    void *hook = (void *)OnTextMade; float a, b, c; float seven = 7;
    __asm {
        pushad
        movss xmm7, seven
        movss xmm3, seven
        mov esi, text
        mov edi, say
        mov eax, hook
        call eax
        movss a, xmm1
        movss b, xmm0
        addss xmm7, xmm3
        movss c, xmm7
        popad
    }
    *x = a; *y = b; *keep = c;
}
static float *Drawn(BYTE *text, bool *kept)
{
    void *hook = (void *)OnTextDrawn; float *r; DWORD same;
    __asm {
        pushad
        mov esi, text
        mov ecx, 1234h
        mov edi, 5678h
        mov eax, hook
        call eax
        mov r, eax
        sub ecx, 1234h
        sub edi, 5678h
        or ecx, edi
        mov same, ecx
        popad
    }
    *kept = !same;
    return r;
}
static __declspec(noinline) const float *Ask(const float *(__fastcall *f)(void *), BYTE **from)
{
    // where the call comes back to, found out by asking once
    const float *r; DWORD back; void *fn = (void *)f;
    __asm {
        mov eax, offset here
        mov back, eax
        mov ecx, 0
        mov eax, fn
        call eax
    here:
        mov r, eax
    }
    *from = (BYTE *)back;
    return r;
}

static void TestPlaces(const std::string &dir)
{
    g_log = Said; g_filmScale = g_scaleNow; g_matrixPlain = g_plain; g_matrixScaled = g_scaled; g_filmReady = (void *)GameFilmReady;
    g_hud = Hud(); g_hud.size = 0.7f;
    Bytes film = Load(dir + "\\Palantir.apt"), table = Load(dir + "\\Palantir.const"), was = film;
    BYTE owner[32] = {1, 0, 0, 0, 8, 0, 8, 0}; strcpy((char *)owner + 8, "Palantir"); BYTE *name = owner, **user = &name;
    void *hook = (void *)OnFilmReady, *f = film.data(), *t = table.data(); DWORD before, after;
    __asm {
        mov before, esp
        push user
        push t
        push f
        push 42
        mov eax, hook
        call eax
        add esp, 16
        mov after, esp
    }
    Check("places: the game still gets its film", g_times == 1 && g_a[0] == (void *)42 && g_a[1] == f && g_a[2] == t && g_a[3] == (void *)user && before == after);
    printf("    log: %s\n", g_said);
    Check("places: and the film has been changed", film != was && Near(g_hudKx, 0.525f) && Near(g_hudKy, 0.7f));
    Check("places: buttons around buildings are square and smaller", Near(g_ringWide * 2560, 63) && Near(g_ringHigh * 1440, 63));
    name = 0; f = was.data(); FilmReady((BYTE *)f, (BYTE *)t, user); FilmReady((BYTE *)f, (BYTE *)t, 0); Check("places: a film without a name is no problem", true);

    BYTE text[0x30], say[0x60]; float x, y, keep; memset(text, 0xCC, sizeof text); memset(say, 0, sizeof say); text[0x2C] = 1;
    *(float *)(say + 0x48) = 14; Made(text, say, &x, &y, &keep);
    bool kept; float *m = Drawn(text, &kept);
    Check("text: one from a menu is made and drawn as before", x == 2.5f && y == 1.875f && keep == 14 && !text[0x2F] && m == g_plain && kept);
    *(DWORD *)(say + 0x48) |= Hud::kTextMark; Made(text, say, &x, &y, &keep); m = Drawn(text, &kept);
    Check("text: one of the panel is made in its final size", Near(x, 2.5f * 0.525f) && Near(y, 1.875f * 0.7f) && Near(x, y) && text[0x2F] == 1 && kept);
    Check("text: and not squeezed again when drawn", Near(m[0], 1) && Near(m[3], 1) && m[4] == 100 && m[5] == 200);
    *(float *)(say + 0x48) = 14; *(DWORD *)(say + 0x48) |= Hud::kHeroMark; Made(text, say, &x, &y, &keep);
    g_plain[0] = 0.675f; g_plain[3] = 0.9f; m = Drawn(text, &kept);
    Check("text: one at a hero is made in the size of the heroes", Near(x, 2.5f * 0.675f) && Near(y, 1.875f * 0.9f) && Near(m[0], 1) && Near(m[3], 1) && text[0x2F] == 2);
    text[0x2C] = 0; Check("text: the other kind uses the other matrix", Drawn(text, &kept) == g_scaled && kept);

    BYTE *from; g_askScale[0] = g_askScale[1] = g_askInverse[0] = g_askInverse[1] = 0;
    const float *s = Ask(OnAskScale, &from), *v = Ask(OnAskInverse, &from);
    Check("scale: everybody else gets the usual one", s == g_scaleNow && v == g_scaleNow + 2);
    g_askScale[1] = from; g_askInverse[1] = from; s = Ask(OnAskScale, &from); v = Ask(OnAskInverse, &from);
    Check("scale: the panel gets the smaller one", Near(s[0], 1.3125f) && Near(s[1], 1.3125f) && Near(v[0] * s[0], 1) && Near(v[1] * s[1], 1));
    g_moveSignal = [](void *, DWORD l, const char *, const void *, float *x, float *y) -> int { return l == 7 ? (int)(*x * 100) : 0; };
    float gx = 100, gy = 600; int said = OnMoveSignal(0, 7, "MoveRadarPing", 0, &gx, &gy);
    Check("signal: changed on its way to the film", said == (int)(((100 - 14 * 0.525f) / 0.525f + 14 * 0.525f) * 100));
    g_hud.campaign = true; HudSize(); s = Ask(OnAskScale, &from);
    Check("scale: on the map of the War of the Ring, the usual one", s[0] == 2.5f && s[1] == 1.875f);
}

int main(int argc, char **argv)
{
    Hud h; h.size = 0.7f;
    h.Measure(1, 1); Check("shape: 4:3 keeps its shape", Near(h.kx, 0.7f) && Near(h.ky, 0.7f));
    h.Measure(1.25f, 1.3333f); Check("shape: 5:4 is not made wider", Near(h.kx, 0.7f));
    h.Measure(0, 0); Check("shape: no screen known yet", Near(h.kx, 0.7f) && Near(h.ky, 0.7f));
    if (argc > 1) { TestFilm(argv[1]); TestPlaces(argv[1]); }
    printf(bad ? "%d WRONG\n" : "all ok\n", bad);
    return bad;
}
