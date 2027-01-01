// Calls our two newest hooks the way the game would, with made-up objects. No game code involved.
#include <windows.h>
#include <stdio.h>
#include "../src/patch.h"
#include "../src/tilt.h"
#include <math.h>

extern "C" void OnPoseKind();
extern "C" void OnLetterDone();
extern "C" DWORD g_allocLetter;
extern "C" void OnPlaceKey();
extern "C" void OnOffsetKey();
extern "C" DWORD g_extraFrame, g_drawKey;

static int bad = 0;
static void Check(const char *what, bool ok) { printf("%-62s %s\n", what, ok ? "ok" : "WRONG"); if (!ok) bad++; }

// ---- pose kind ----
static DWORD g_kind;
static __declspec(naked) void Kind() { __asm { mov eax, g_kind
    ret } }
static void *g_animVt[32]; static void **g_anim = g_animVt;
static BYTE g_model[0x200];

// 1 = the game would take the blending routine
static int Blends(DWORD kind, float frame)
{
    g_kind = kind; g_animVt[0x54 / 4] = (void *)Kind; *(float *)(g_model + 0x108) = frame;
    int result, kept; void *hook = (void *)OnPoseKind, *anim = &g_anim;
    __asm {
        push esi
        push ebx
        mov ebx, hook
        mov ecx, anim
        mov eax, [ecx]
        lea esi, g_model
        call ebx
        setne al
        movzx eax, al
        mov result, eax
        lea eax, g_model
        cmp eax, esi
        sete al
        movzx eax, al
        mov kept, eax
        pop ebx
        pop esi
    }
    return kept ? result : -1;
}

// ---- finished letter ----
static DWORD g_gotSize; static BYTE g_record[16];
static void *__cdecl Alloc(DWORD size) { g_gotSize = size; return g_record; }

static void *Finish(void *font, WORD *px, int w, int h, int *regsKept)
{
    void *result, *hook = (void *)OnLetterDone; int kept;
    static DWORD s_px, s_w, s_h, s_font, s_hook, s_result, s_kept;
    s_px = (DWORD)px; s_w = w; s_h = h; s_font = (DWORD)font; s_hook = (DWORD)hook;
    __asm {
        pushad
        sub esp, 100h
        mov eax, s_px
        mov [esp + 44h], eax
        mov eax, s_h
        mov [esp + 58h], eax
        mov esi, s_w
        mov ebx, s_font
        mov edi, esp
        push 0Ch
        call s_hook
        mov s_result, eax
        add esp, 4
        xor ecx, ecx
        cmp edi, esp
        jne no
        cmp esi, s_w
        jne no
        cmp ebx, s_font
        jne no
        inc ecx
    no:
        mov s_kept, ecx
        mov esp, edi
        add esp, 100h
        popad
    }
    result = (void *)s_result; kept = (int)s_kept; *regsKept = kept;
    return result;
}

// ---- remembered places ----
static BYTE g_unit[0x500];
static int Remembered(void *hook, DWORD frame, DWORD *key)      // 1 = the game would reuse the old place
{
    static DWORD s_hook, s_frame, s_key, s_same;
    s_hook = (DWORD)hook; s_frame = frame;
    __asm {
        pushad
        lea esi, g_unit
        mov eax, s_frame
        mov ebx, s_frame
        call s_hook
        sete al
        movzx eax, al
        mov s_same, eax
        mov s_key, ebx
        popad
    }
    *key = s_key;
    return (int)s_same;
}

// draws a unit for a while like the mod does: 4 pictures per game frame, the lean follows a sine
static void TestTilt()
{
    static TiltMemory m; int unit, other; float worst = 0, last = 0, late = 0; bool all = true, lean = true;
    for (unsigned phase = 1; phase <= 300; phase++)
        for (int k = 0; k < 4; k++)
        {
            bool fresh = k == 0; float want = 0.2f * sinf(phase * 0.15f), v[4] = {0, 0, 0, 0};
            if (fresh) for (float &x : v) x = want;
            all &= m.Apply(&unit, phase, k * 0.25f, fresh, v);
            lean &= v[0] == v[1] && v[1] == v[3];
            if (phase > 1 || k) worst = max(worst, fabsf(v[0] - last));
            late = max(late, fabsf(v[0] - want));
            last = v[0];
        }
    Check("lean: every picture gets one", all && lean);
    printf("    biggest step between pictures %.4f (jumping between leaning and upright would be 0.2)\n", worst);
    Check("lean: no jumps between pictures", worst < 0.012f);
    Check("lean: stays close to the game's own value", late < 0.05f);
    float v[4] = {1, 2, 3, 4};
    Check("lean: a unit without one gets none", !m.Apply(&other, 300, 0.5f, false, v) && v[0] == 1 && v[3] == 4);
    Check("lean: not reused in a later frame", !m.Apply(&unit, 301, 0.5f, false, v));
    Check("lean: first time on screen starts right there", m.Apply(&other, 400, 0.0f, true, v) && v[0] == 1 && v[3] == 4);
    float w[4] = {0.5f, 0.5f, 0.5f, 0.5f};
    Check("lean: back on screen after a while, no slow drift", m.Apply(&unit, 400, 0.0f, true, w) && w[0] == 0.5f);
    static TiltMemory big; static char many[20000 * 16]; bool ok = true;
    for (int i = 0; i < 20000; i++) { float a[4] = {(float)i, 0, 0, 0}, b[4] = {0}; ok &= big.Apply(many + i * 16, 5, 1, true, a) && big.Apply(many + i * 16, 5, 1, false, b) && b[0] == i; }
    Check("lean: more units than memory slots is fine", ok);
}

// ---- STEAM in the main menu, its label, and the lines in the LAN menu ----
typedef char *Text;
extern "C" { extern bool g_viaSteam, g_steamButton; extern void(__fastcall *g_openLan)(void *, int, void *);
    extern void(__fastcall *g_copyText)(Text *, int, const Text *), (__fastcall *g_setText)(Text *, int, const wchar_t *), (__fastcall *g_freeText)(Text *);
    extern BYTE **g_lan; extern DWORD *g_lineColour; extern void(__cdecl *g_addLine)(int, const Text *, DWORD); extern int g_told; extern double g_tellAt;
    void __fastcall OnSteamButton(void *, int, void *); void __fastcall OnNetworkButton(void *, int, void *); void OnLabelEntry(); void TellAboutSteam(double, int); }
static int g_opened, g_alive; static void *g_menu, *g_arg; static wchar_t g_line[200]; static int g_lines; static DWORD g_gotColour; static int g_gotList;
static void __fastcall FakeOpen(void *m, int, void *a) { g_opened++; g_menu = m; g_arg = a; }
static void __fastcall FakeCopy(Text *t, int, const Text *f) { *t = *f; }
static void __fastcall FakeSet(Text *t, int, const wchar_t *s) { char *b = new char[8 + (wcslen(s) + 1) * 2]; wcscpy((wchar_t *)(b + 8), s); *t = b; g_alive++; }
static void __fastcall FakeFree(Text *t) { delete[] *t; *t = 0; g_alive--; }
static void __cdecl FakeLine(int list, const Text *t, DWORD c) { wcscpy(g_line, (wchar_t *)(*t + 8)); g_lines++; g_gotList = list; g_gotColour = c; }
// calls the entry as the game does: text in ecx, name at esi + 4, the found text on the stack; says whether the registers survive
static bool Label(Text *text, const Text *found, BYTE *field)
{
    int before, after, s, b, d; void *entry = (void *)OnLabelEntry;
    __asm {
        mov before, esp
        mov esi, field
        mov ebx, 1234
        mov edi, 5678
        mov ecx, text
        push found
        call entry
        mov after, esp
        mov s, esi
        mov b, ebx
        mov d, edi
        mov esp, before
    }
    return before == after && s == (int)field && b == 1234 && d == 5678;
}
static void TestSteamMenu()
{
    g_openLan = FakeOpen; int menu, arg;
    OnSteamButton(&menu, 0, &arg); Check("STEAM: opens the LAN menu, over Steam", g_opened == 1 && g_viaSteam && g_menu == &menu && g_arg == &arg);
    OnNetworkButton(&menu, 0, &arg); Check("NETWORK: opens it on the real network", g_opened == 2 && !g_viaSteam);

    g_copyText = FakeCopy; g_setText = FakeSet; g_freeText = FakeFree;
    char online[] = "........APT:Online", network[] = "........APT:Network"; wchar_t was[] = L"....ORIGINAL"; Text found = (char *)was, text = 0;
    struct { int first; char *name; } field = { 1, online };
    g_steamButton = true;
    Check("label: ONLINE becomes STEAM, registers and stack kept", Label(&text, &found, (BYTE *)&field) && !wcscmp((wchar_t *)(text + 8), L"STEAM")); FakeFree(&text);
    field.name = network; Check("label: the others stay", Label(&text, &found, (BYTE *)&field) && text == found);
    field.name = 0; Check("label: without a name", Label(&text, &found, (BYTE *)&field) && text == found);
    g_steamButton = false; field.name = online; Check("label: without Steam the button stays ONLINE", Label(&text, &found, (BYTE *)&field) && text == found);

    BYTE lan[0x60] = {}, *theLan = 0; DWORD colour = 0xFFABCDEF; g_lan = &theLan; g_lineColour = &colour; g_addLine = FakeLine; g_viaSteam = true; g_alive = 0;
    g_told = -1; g_tellAt = 1000;
    TellAboutSteam(5000, 0); Check("lines: nothing while the menu is closed", g_lines == 0);
    theLan = lan; TellAboutSteam(900, 0); Check("lines: nothing before the chat is there", g_lines == 0);
    TellAboutSteam(1100, 0); Check("lines: ready, in the game's own colour and list", g_lines == 1 && wcsstr(g_line, L"ready") && g_gotColour == colour && g_gotList == 1);
    TellAboutSteam(3000, 0); Check("lines: not again", g_lines == 1);
    TellAboutSteam(3001, 1); Check("lines: one friend", g_lines == 2 && wcsstr(g_line, L"1 friend."));
    TellAboutSteam(5000, 3); Check("lines: three friends", g_lines == 3 && wcsstr(g_line, L"3 friends"));
    *(void **)(lan + 0x44) = lan; TellAboutSteam(7000, 1); Check("lines: quiet inside a game", g_lines == 3);
    *(void **)(lan + 0x44) = 0; TellAboutSteam(8000, 0); Check("lines: friends have left", g_lines == 4 && wcsstr(g_line, L"left"));
    g_viaSteam = false; TellAboutSteam(12000, 2); Check("lines: none on the real network", g_lines == 4); g_viaSteam = true;
    g_told = -2; g_tellAt = 20000; TellAboutSteam(21000, 0); TellAboutSteam(25000, 0); Check("lines: Steam isn't running, said once", g_lines == 5 && wcsstr(g_line, L"not connected"));
    g_told = -3; g_tellAt = 30000; TellAboutSteam(31000, 0); TellAboutSteam(35000, 0); Check("lines: administrator, said once", g_lines == 6 && wcsstr(g_line, L"XP mode"));
    Check("lines: every text was given back", g_alive == 0);
    g_lan = 0;
}

int main()
{
    Check("compressed animation: blends as before", Blends(1, 4) == 1 && Blends(1, 4.5f) == 1);
    Check("plain animation on a whole frame: original routine", Blends(0, 0) == 0 && Blends(0, 7) == 0 && Blends(0, 250) == 0);
    Check("plain animation between frames: blends", Blends(0, 0.25f) == 1 && Blends(0, 7.5f) == 1 && Blends(0, 249.99f) == 1);

    DWORD key;
    g_extraFrame = 0; *(DWORD *)(g_unit + 0x244) = 77; *(DWORD *)(g_unit + 0x204) = 77;
    Check("place, game frame: as before", Remembered((void *)OnPlaceKey, 77, &key) == 1 && key == 77 && Remembered((void *)OnPlaceKey, 78, &key) == 0 && key == 78);
    Check("offset, game frame: as before", Remembered((void *)OnOffsetKey, 77, &key) == 1 && Remembered((void *)OnOffsetKey, 78, &key) == 0);
    g_extraFrame = 1; g_drawKey = 0x80000005;
    Check("place, extra frame: worked out again", Remembered((void *)OnPlaceKey, 77, &key) == 0 && key == 0x80000005);
    *(DWORD *)(g_unit + 0x244) = key;
    Check("place, same extra frame: only once", Remembered((void *)OnPlaceKey, 77, &key) == 1);
    g_drawKey++;
    Check("place, next extra frame: again", Remembered((void *)OnPlaceKey, 77, &key) == 0 && key == 0x80000006);
    Check("offset, extra frame: worked out again", Remembered((void *)OnOffsetKey, 77, &key) == 0);
    g_extraFrame = 0;
    TestTilt();
    TestSteamMenu();

    g_allocLetter = (DWORD)Alloc;
    BYTE font[0x80] = {}; int kept;
    // a 6x5 letter with one solid column, one half column, guard pixels around it
    WORD px[2 + 6 * 5 + 2];
    auto fill = [&](int full) { for (auto &p : px) p = 0x1234; for (int i = 0; i < 30; i++) px[2 + i] = (WORD)(i % 6 == 2 ? full : i % 6 == 3 ? full / 4 : 0); };
    *(int *)(font + 0x40) = 4; fill(240);
    void *r = Finish(font, px + 2, 6, 5, &kept);
    Check("letter: record allocated, registers and stack kept", r == g_record && g_gotSize == 12 && kept == 1);
    bool format = true; for (int i = 0; i < 30; i++) format &= (px[2 + i] & 0xFFF) == 0xFFF;
    Check("letter: pixels are in the game's format", format);
    Check("letter: nothing written outside it", px[0] == 0x1234 && px[1] == 0x1234 && px[32] == 0x1234 && px[33] == 0x1234);
    Check("letter: solid stays solid, empty stays empty", px[2 + 14] >> 12 == 15 && px[2 + 12] >> 12 == 0 && px[2 + 13] >> 12 == 0);
    Check("letter: faint edge gets fainter", px[2 + 15] >> 12 < 4);

    *(int *)(font + 0x40) = 1; for (int i = 0; i < 30; i++) px[2 + i] = (WORD)(i % 16);
    Finish(font, px + 2, 6, 5, &kept);
    bool same = kept == 1; for (int i = 0; i < 30; i++) same &= px[2 + i] == (WORD)((i % 16) << 12 | 0xFFF);
    Check("unsmoothed font: exactly the original pixels", same);

    *(int *)(font + 0x40) = 4; fill(240); Finish(font, px + 2, 0, 5, &kept);
    Check("letter without width: left alone", kept == 1 && px[2 + 14] == 240);
    static WORD big[300 * 280]; for (auto &p : big) p = 120; Finish(font, big, 300, 280, &kept);
    Check("very large letter: original look, no overflow", kept == 1 && big[0] == (WORD)(8 << 12 | 0xFFF) && big[300 * 280 - 1] == (WORD)(8 << 12 | 0xFFF));
    printf(bad ? "%d WRONG\n" : "all ok\n", bad);
    return bad;
}
