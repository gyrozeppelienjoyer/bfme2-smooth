// BFME2 Smooth - finds the places in the game's code and hooks them.
#include "patch.h"
#include "timing.h"
#include "counter.h"
#include "sharpui.h"
#include "sharptext.h"
#include "tilt.h"
#include "camera.h"
#include "particles.h"
#include "ground.h"
#include "hud.h"
#include "edges.h"
#include "steamlan.h"
#include <mmsystem.h>
#include <intrin.h>
#include <string.h>
#include <math.h>
#include <initializer_list>

// ---- the parts of the game's objects that we use ----------------------------------------------------

struct Engine                       // checked against the code by the patterns below
{
    void **vtable;
    BYTE pad04[0x0C - 0x04];
    int fpsLimit;                   // +0Ch, 30
    BYTE pad10[0x34 - 0x10];
    int phase;                      // +34h, 1..6, higher while a tick is held back
    int framesPerTick;              // +38h
    float blend;                    // +3Ch, 0 = old position, 1 = new position
};
static_assert(offsetof(Engine, fpsLimit) == 0x0C && offsetof(Engine, phase) == 0x34 && offsetof(Engine, blend) == 0x3C, "layout");

static const int kClientAdvanced = 0xC8;            // byte in the game client: "time advanced in this pass"
static const int kVtClientFrame = 0x9C / 4;         // engine: update the client and draw

static BYTE **g_client;                             // -> the game client pointer
static void **g_network;                            // -> the network object, null in single player
static BYTE *g_limiterOn;                           // the game's "limit the frame rate" flag
static float *g_netFactor;                          // the game's network speed factor
static DWORD *g_syncTime;                           // animation clock, ms
static int *g_frameMs;                              // animation clock step, 33

static IDirect3DDevice9 **g_device;                  // -> the game's Direct3D device

static Timing g_time;
static FpsCounter g_counter;
static SharpText g_text;
static TiltMemory g_tilts;
static DynamicCamera g_camera;
static Edges g_edges;                                // see edges.h
static SteamLan g_steam;                             // see steamlan.h
static ParticleMemory g_particles;
static Hud g_hud;
static LogFn g_log;
static LARGE_INTEGER g_qpf, g_qpc0;

extern "C" {
DWORD g_drawKey;                                    // stands in for the game's frame number on extra frames
DWORD g_extraFrame;                                 // 1 while drawing a frame in which time did not advance
unsigned g_posePlain, g_poseBlended, g_poseCompressed;   // for the log: how models were posed
float g_scrollScale = 1, g_scrollTmp[2];
float g_phasesPerTick = 6;                          // for wheels: drawn frames per tick, stock 6
DWORD g_scrollBy, g_spellUpdate, g_allocLetter, g_handOver;                    // the game's own functions
}
static float g_zoomStep = 0.08f, g_shakeKeep = 0.75f;
static double g_scrollLast = -1000;
static unsigned g_scrollFrame;                      // drawn frame of the last scroll
static float g_adjust = 0.3f;                       // how fast the camera's height follows the ground, per drawn frame
static BYTE **g_settings;                           // -> the game's global settings
static const int kAdjustSpeed = 0xAB0;              // in there: CameraAdjustSpeed, per stock frame

static bool Write(void *at, const void *bytes, DWORD n);
static double Now()
{
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return (double)(t.QuadPart - g_qpc0.QuadPart) * 1000.0 / (double)g_qpf.QuadPart;
}

// For the log: do units really get a new animation frame on our extra frames? One slot per unit.
struct Seen { void *unit; float frame, x, y; bool moving; };
static Seen g_seen[1024];
static unsigned g_unitDraws, g_unitExtra, g_unitMoved, g_bodyExtra, g_bodyMoved, g_tilted;

static void __fastcall OnUnitFrame(BYTE *unit)
{
    Seen &s = g_seen[((DWORD)unit >> 4) % 1024];
    float frame = *(float *)(unit + 0x114);
    g_unitDraws++;
    if (*(void **)(unit + 0x110) && s.unit == unit && g_extraFrame) { g_unitExtra++; if (s.frame != frame) g_unitMoved++; }
    BYTE *drawable = *(BYTE **)(unit + 8);          // +208h: where it is drawn, a 3x4 matrix
    float x = drawable ? *(float *)(drawable + 0x214) : 0, y = drawable ? *(float *)(drawable + 0x224) : 0;
    bool moved = s.unit == unit && (s.x != x || s.y != y);
    if (!g_extraFrame) s.moving = moved;
    else if (s.unit == unit && s.moving) { g_bodyExtra++; if (moved) g_bodyMoved++; }
    if (s.unit != unit) s.moving = false;
    s.unit = unit; s.frame = frame; s.x = x; s.y = y;
}

static unsigned g_blendSeen, g_blended, g_pushFrames, g_buttonFrames;
static unsigned g_rightScrolls, g_quickClicks, g_orders;      // what the right mouse button did
static unsigned g_slopesBetter; static bool g_slopesPure;
static unsigned g_groundMade, g_groundNear; static double g_groundMs, g_groundMost;     // pieces of ground
static unsigned g_cornerFrames, g_cornerButtons;    // cursor at the bottom left, where the game has its buttons
static unsigned g_heldAgain;                        // how often the mouse had to be locked in again
static float g_highest;                             // camera height above the ground
static double g_blendMs;

static void LogAnimations(unsigned frames)
{
    if (!frames) return;
    if (g_unitDraws)
        g_log("  animations: %u units a frame, new pose on %.0f%% of the extra frames; posed: %u compressed, %u plain between frames, %u plain on whole frames",
              g_unitDraws / frames, g_unitExtra ? 100.0 * g_unitMoved / g_unitExtra : 0.0, g_poseCompressed, g_poseBlended, g_posePlain);
    if (g_bodyExtra || g_tilted)
        g_log("  movement: units on the move changed place on %.0f%% of the extra frames; %u leans drawn", g_bodyExtra ? 100.0 * g_bodyMoved / g_bodyExtra : 0.0, g_tilted);
    if (g_blended) g_log("  effects: %u particles a frame, %u of them drawn between their old and new place, %.2f ms a frame", g_blendSeen / frames, g_blended / frames, g_blendMs / frames);
    if (g_pushFrames || g_buttonFrames)
        g_log("  camera: taken along by the cursor on %.0f%% of the frames, cursor over buttons on %.0f%%, up to %.0f high", 100.0 * g_pushFrames / frames, 100.0 * g_buttonFrames / frames, g_highest);
    if (g_orders || g_rightScrolls || g_quickClicks)
        g_log("  right button: %u presses, scrolled the map %u times, kept from scrolling during a quick click %u times", g_orders, g_rightScrolls, g_quickClicks);
    g_orders = g_rightScrolls = g_quickClicks = 0;
    if (g_cornerFrames) g_log("  camera: cursor at the bottom left on %.0f%% of the frames, over buttons on %.0f%% of those", 100.0 * g_cornerFrames / frames, 100.0 * g_cornerButtons / g_cornerFrames);
    if (g_heldAgain) g_log("  mouse: locked into the game again %u times", g_heldAgain);
    g_cornerFrames = g_cornerButtons = g_heldAgain = 0;
    g_blended = g_blendSeen = g_pushFrames = g_buttonFrames = 0; g_highest = 0; g_blendMs = 0;
    g_bodyExtra = g_bodyMoved = g_tilted = 0;
    g_unitDraws = g_unitExtra = g_unitMoved = g_poseCompressed = g_poseBlended = g_posePlain = 0;
}

static void LogStats(double now)
{
    static double since = -1;
    static unsigned draws, phases, ticks, holds, resyncs;
    if (since < 0) since = now;
    if (now - since < 10000) return;
    double s = (now - since) / 1000;
    g_log("%.0f s: %.1f fps, %.2f ticks/s (stock 5.05), %.1f phases/s, held %u, resync %u%s", now / 1000,
          (g_time.draws - draws) / s, (g_time.ticks - ticks) / s, (g_time.phases - phases) / s,
          g_time.holds - holds, g_time.resyncs - resyncs, *g_network ? ", network" : "");
    LogAnimations(g_time.draws - draws);
    SharpStats(g_log);
    if (g_steam.sent || g_steam.got) { g_log("  steam play: %u packets sent, %u received, %u lost, %d friends", g_steam.sent, g_steam.got, g_steam.lost, g_steam.friendsHere); g_steam.sent = g_steam.got = g_steam.lost = 0; }
    if (g_edges.worlds) { g_log("  smooth edges: %d samples per pixel, picture read %.1f times a frame", g_edges.samples, (double)g_edges.copies / g_edges.worlds); g_edges.worlds = g_edges.copies = 0; }
    if (g_slopesBetter) { g_log("  slanted surfaces: better filter set %u times%s", g_slopesBetter, g_slopesPure ? " (pure device)" : ""); g_slopesBetter = 0; }
    if (g_groundMade) { g_log("  sharp ground: %u near and %u far pieces made, %.2f ms each, at most %.2f", g_groundNear, g_groundMade - g_groundNear, g_groundMs / g_groundMade, g_groundMost); g_groundMade = g_groundNear = 0; g_groundMs = g_groundMost = 0; }
    static unsigned letters;
    if (g_text.letters != letters) g_log("  sharp text: %u letters drawn", letters = g_text.letters);
    since = now;
    draws = g_time.draws; phases = g_time.phases; ticks = g_time.ticks; holds = g_time.holds; resyncs = g_time.resyncs;
}

// ---- hooks -----------------------------------------------------------------------------------------

// In the engine's update, around "draw, then see whether time is frozen". The result goes back into that
// check: 1 = treat this pass as frozen, 0 = run the next phase.
// ---- mouse ----

static bool g_holdMouse;

// Keeps the cursor inside the game's picture. The game asks Windows for that only once, when it gets the focus, and
// Windows drops it again, e.g. when the screen mode changes. Then the mouse slips onto the next monitor.
// Returns whether it had to be set again.
static bool HoldMouseIn(HWND window)
{
    RECT r, now; POINT corner = {0, 0}; MONITORINFO m = {sizeof m};
    if (!window || IsIconic(window) || !GetClientRect(window, &r) || !ClientToScreen(window, &corner)) return false;
    if (r.right < 640 || r.bottom < 480) return false;                          // a message box, not the game
    OffsetRect(&r, corner.x, corner.y);
    if (GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &m) && !IntersectRect(&r, &r, &m.rcMonitor)) return false;
    if (GetClipCursor(&now) && EqualRect(&now, &r)) return false;
    return ClipCursor(&r) != 0;
}

// Once per drawn frame. Only while the game is in front: Alt+Tab gives the mouse back.
static void RightButton(double now);
static void HoldMouse()
{
    static bool held;
    HWND window = GetForegroundWindow();
    DWORD process = 0;
    if (window) GetWindowThreadProcessId(window, &process);
    if (process == GetCurrentProcessId())
    {
        if (HoldMouseIn(window)) { held = true; g_heldAgain++; }
    }
    else if (held) { held = false; ClipCursor(0); }
}

// ---- slanted surfaces ----
//
// Seen at an angle, ground and walls get blurry, because the game uses the plainest filter. Graphics cards have a better
// one ("anisotropic"). The game and its shaders all set their filters through this one Direct3D function.

static IDirect3DDevice9 **g_filterDevice;           // -> the game's device, null = off
static HRESULT(__stdcall *g_setSampler)(IDirect3DDevice9 *, DWORD, D3DSAMPLERSTATETYPE, DWORD);

static DWORD g_wanted[16][2];                  // what the game last asked for: [0] the filter, [1] between smaller copies

static DWORD Sampler(IDirect3DDevice9 *dev, DWORD s, D3DSAMPLERSTATETYPE type)
{
    DWORD v;
    if (SUCCEEDED(dev->GetSamplerState(s, type, &v))) return v;
    g_slopesPure = true;                            // some devices don't tell: then we go by what the game asked for
    return g_wanted[s][type == D3DSAMP_MIPFILTER];
}

static HRESULT __stdcall OnSetSampler(IDirect3DDevice9 *dev, DWORD s, D3DSAMPLERSTATETYPE type, DWORD v)
{
    if (s >= 16) return g_setSampler(dev, s, type, v);
    if (type == D3DSAMP_MAXANISOTROPY) v = 16;
    else if (type == D3DSAMP_MINFILTER)
    {
        g_wanted[s][0] = v;
        // only where smaller copies of the picture are in use: not for the UI, shadows and screen effects
        if (v == D3DTEXF_LINEAR && Sampler(dev, s, D3DSAMP_MIPFILTER) != D3DTEXF_NONE) { v = D3DTEXF_ANISOTROPIC; g_setSampler(dev, s, D3DSAMP_MAXANISOTROPY, 16); g_slopesBetter++; }
    }
    else if (type == D3DSAMP_MIPFILTER)
    {
        g_wanted[s][1] = v;
        DWORD now = Sampler(dev, s, D3DSAMP_MINFILTER);
        if (v == D3DTEXF_POINT && now != D3DTEXF_POINT) v = D3DTEXF_LINEAR;     // no visible steps between the copies
        if (v != D3DTEXF_NONE && now == D3DTEXF_LINEAR) { g_setSampler(dev, s, D3DSAMP_MINFILTER, D3DTEXF_ANISOTROPIC); g_setSampler(dev, s, D3DSAMP_MAXANISOTROPY, 16); g_slopesBetter++; }
        if (v == D3DTEXF_NONE && (now == D3DTEXF_ANISOTROPIC || now == D3DTEXF_LINEAR)) g_setSampler(dev, s, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
    }
    return g_setSampler(dev, s, type, v);
}

static void SharpenSlopes()                         // once per frame: is there a new device?
{
    IDirect3DDevice9 *dev = *g_filterDevice;
    static void **done;
    if (!dev) return;
    void **slot = *(void ***)dev + 69, *ours = (void *)OnSetSampler;
    if (*slot == ours) { done = *(void ***)dev; return; }
    // Direct3D sometimes puts its own function back: then ours goes in again. Anything else there is an overlay on top of
    // ours, and stays: it calls us.
    if (*(void ***)dev == done && *slot != (void *)g_setSampler) return;
    done = *(void ***)dev;
    g_setSampler = (HRESULT(__stdcall *)(IDirect3DDevice9 *, DWORD, D3DSAMPLERSTATETYPE, DWORD))*slot;
    if (!Write(slot, &ours, 4)) { g_log("slanted surfaces: can't get at Direct3D"); g_filterDevice = 0; }
}

extern "C" { extern BYTE **g_lan; void TellAboutSteam(double now, int n); }      // further down
static DWORD __cdecl OnEngineUpdate(Engine *e, DWORD frozen)
{
    static bool first = true;
    if (first) { first = false; timeBeginPeriod(1); g_log("running"); }
    if (g_holdMouse) HoldMouse();
    RightButton(Now());
    if (g_filterDevice) SharpenSlopes();
    if (g_lan) TellAboutSteam(Now(), g_steam.friendsHere);
    BYTE *client = *g_client;
    bool limiter = *g_limiterOn != 0;
    bool advanced = client && client[kClientAdvanced] != 0;
    double now = Now();

    e->blend = g_time.BeginFrame(now, advanced, e->phase, limiter, e->fpsLimit, g_netFactor);
    double scale = g_time.StepScale();
    g_zoomStep = (float)(1 - pow(1 - 0.08, scale));
    g_shakeKeep = (float)pow(0.75, scale);
    g_phasesPerTick = (float)(e->framesPerTick / (scale > 0.02 ? scale : 0.02));
    if (g_settings && *g_settings)
    {
        float a = *(float *)(*g_settings + kAdjustSpeed);
        g_adjust = a > 0 && a < 1 ? (float)(1 - pow(1 - a, scale)) : a;
    }
    g_extraFrame = client && !advanced;
    g_drawKey = 0x80000000u | g_time.draws;         // never equal to a real frame number
    ((void(__fastcall *)(Engine *))e->vtable[kVtClientFrame])(e);
    g_extraFrame = 0;
    LogStats(now);

    if ((BYTE)frozen) { g_time.Frozen(); return 1; }
    bool reset;
    bool due = g_time.Due(Now(), e->phase, *g_limiterOn != 0, *g_network != 0, &reset);
    if (reset) e->phase = 6;
    return due ? 0 : 1;
}

// The main loop's frame limiter. Returns timeGetTime() for the game's own bookkeeping.
static DWORD __cdecl OnFrameLimiter()
{
    double deadline = g_time.FrameDeadline(), now;
    while ((now = Now()) < deadline)
        if (deadline - now > 2.5) Sleep(1); else { YieldProcessor(); SwitchToThread(); }
    g_time.FrameDone(now);
    return timeGetTime();
}

// The animation clock: stock adds 33 ms per game frame, we spread that over our frames.
static void __cdecl OnAnimationClock(DWORD frames)
{
    *g_syncTime += g_time.AnimationStep(frames, *g_frameMs);
}

// The finished picture is about to be shown: add the counter, then show it like the game does.
static HRESULT __cdecl OnPresent()
{
    static bool logged = false;
    IDirect3DDevice9 *device = *g_device;
    g_counter.Count(Now());
    HRESULT hr = g_counter.Draw(device);
    if (FAILED(hr) && hr != D3DERR_DEVICELOST && !logged) { logged = true; g_log("counter: can't draw (%08lX)", hr); }
    return device->Present(0, 0, 0, 0);
}

static void __cdecl UpdateScrollScale(const float *delta)
{
    if (g_scrollFrame == g_time.draws) return;      // several scroll sources in one frame share a scale
    double now = Now(), gap = now - g_scrollLast, frame = g_time.dt;
    // Normally called once per drawn frame. If the game only calls it with its own frames, the gap says so.
    double ms = gap > 60 ? frame : gap;
    double s = ms / Timing::kStockFrameMs;
    g_scrollScale = (float)(s > 2 ? 2 : s);
    g_scrollLast = now;
    g_scrollFrame = g_time.draws;
}

// "Is this the first phase of a tick?" Several drawn frames share phase 1 now, but the callers copy
// new to old positions when it is true, so it may be true only once. Only eax may change here.
static __declspec(naked) void OnIsFirstPhase()
{
    __asm {
        xor eax, eax
        cmp g_extraFrame, 0
        jne done
        cmp dword ptr [ecx + 34h], 1
        sete al
    done:
        ret
    }
}

// view->scrollBy(Coord2D *delta)
static __declspec(naked) void OnScrollBy()
{
    __asm {
        push ecx
        push dword ptr [esp + 8]
        call UpdateScrollScale
        add esp, 4
        pop ecx
        mov eax, [esp + 4]
        test eax, eax
        jz pass
        movss xmm0, dword ptr [eax]
        mulss xmm0, g_scrollScale
        movss g_scrollTmp, xmm0
        movss xmm0, dword ptr [eax + 4]
        mulss xmm0, g_scrollScale
        movss g_scrollTmp + 4, xmm0
        mov dword ptr [esp + 4], offset g_scrollTmp
    pass:
        jmp g_scrollBy
    }
}

// The power menu fills in its texts and button states on every drawn frame. Keep that at the stock rate. Time may stand
// still meanwhile: outside multiplayer this menu pauses the game, and then there are only extra frames.
static bool __cdecl SpellMenuDue()
{
    static double last = -1000;
    double now = Now();
    if (g_extraFrame && now - last < 1.2 * Timing::kStockFrameMs) return false;
    last = now;
    return true;
}
static __declspec(naked) void OnSpellMenu()
{
    __asm {
        push ecx
        call SpellMenuDue
        pop ecx
        test al, al
        je skip
        jmp g_spellUpdate
    skip:
        ret
    }
}

// A letter is finished. Every pixel still holds its block's sum, because the store in the loop was replaced too.
static void __cdecl OnLetter(WORD *px, int w, int h, int oversize)
{
    if (!px || w <= 0 || h <= 0) return;
    if (oversize > 1) g_text.Letter(px, w, h, 15 * oversize * oversize);
    else for (int i = 0; i < w * h; i++) px[i] = (WORD)((px[i] > 15 ? 15 : px[i]) << 12 | 0x0FFF);  // fonts without smoothing
}

// Replaces the "allocate the letter's record" call that follows the loop, then does that as well.
// Here: esi = width, ebx = font, caller's [esp+44h] = first pixel, [esp+58h] = height (8 more for the two pushes).
extern "C" __declspec(naked) void OnLetterDone()
{
    __asm {
        push dword ptr [ebx + 40h]
        push dword ptr [esp + 64h]
        push esi
        push dword ptr [esp + 58h]
        call OnLetter
        add esp, 16
        jmp g_allocLetter
    }
}

// A model playing one animation: "which routine poses it?" 0 = the one that rounds to whole animation frames
// (30 a second), anything else = the one that blends between them. Whole frames keep the original routine, so
// positions the game rules read from a model stay exactly the same as on a PC without the mod.
// Here: ecx = animation, eax = its functions, esi = the model, +108h = the animation frame.
extern "C" __declspec(naked) void OnPoseKind()
{
    __asm {
        call dword ptr [eax + 54h]
        test eax, eax
        jnz compressed
        movss xmm0, dword ptr [esi + 108h]
        cvttss2si ecx, xmm0
        cvtsi2ss xmm1, ecx
        ucomiss xmm0, xmm1
        je whole
        inc g_poseBlended
        inc eax                                     // also says "not zero"
        ret
    whole:
        inc g_posePlain
        xor eax, eax
        ret
    compressed:
        inc g_poseCompressed
        test eax, eax
        ret
    }
}

// "Was this unit's place already worked out in this frame?" The game asks with its own frame number, which stands
// still on our extra frames, so units moved only 30 times a second. Here: esi = unit, ebx = frame number, which
// is also what gets remembered afterwards.
extern "C" __declspec(naked) void OnPlaceKey()
{
    __asm {
        cmp g_extraFrame, 0
        je stock
        mov ebx, g_drawKey
    stock:
        cmp dword ptr [esi + 244h], ebx
        ret
    }
}

// The same for the short blend when a unit gets a new offset. Here: esi = unit, eax = frame number.
extern "C" __declspec(naked) void OnOffsetKey()
{
    __asm {
        cmp g_extraFrame, 0
        jne again                                   // also says "not equal"
        cmp dword ptr [esi + 204h], eax
    again:
        ret
    }
}

// Lean and sway of a unit: pitch, roll, yaw, height. The game's function says no when asked again in the same frame.
static bool(__fastcall *g_tilt)(void *unit, int, float *out);
static bool __fastcall OnTilt(void *unit, int, float *out)
{
    bool fresh = g_tilt(unit, 0, out);
    bool have = g_tilts.Apply(unit, g_time.phases, (float)g_time.frac, fresh, out);
    if (have) g_tilted++;
    return have;
}

// Wheels turn by speed / (phases per tick) on every drawn frame. Here: eax = engine, the number goes into xmm1.
extern "C" __declspec(naked) void OnWheelStep()
{
    __asm {
        movss xmm1, g_phasesPerTick
        ret
    }
}

// ---- smoke, fire, magic ----

static void(__fastcall *g_particleUpdate)(BYTE *manager);
static void(__fastcall *g_particleDraw)(BYTE *manager, int, void *info), (__fastcall *g_particleDraw2)(BYTE *manager, int, void *info);
struct Moved { float *at, pos[3]; };
static Moved g_movedParticles[8192];

// Puts every particle between its old and new place, draws, and puts them back.
static void DrawParticles(BYTE *manager, void *info, bool second)
{
    int n = 0;
    BYTE *list = *(BYTE **)(manager + 0x4C);
    if (list && g_time.frac < 1 && (second || manager[0xA8]))
    {
        double t = Now();
        for (BYTE *node = *(BYTE **)list; node != list; node = *(BYTE **)node)
        {
            BYTE *system = *(BYTE **)(node + 8);
            if (!system || (*(int *)(system + 0x0C) == 6) != second) continue;  // the two draw functions share the list
            if (*(DWORD *)(system + 0x98)) continue;                            // interface effects have their own time
            BYTE *store = *(BYTE **)(system + 0xA4);
            if (!store) continue;
            BYTE *p = ((BYTE *(__fastcall *)(BYTE *))(*(void ***)store)[8])(store);
            for (; p; p = *(BYTE **)(p + 0x64))
            {
                float *pos = (float *)(p + 0x1C), out[3];
                g_blendSeen++;
                if (!g_particles.Blend(p, *(DWORD *)(p + 0x58), *(DWORD *)(p + 0x88), g_time.phases, (float)g_time.frac, pos, out)) continue;
                if (n == _countof(g_movedParticles)) continue;
                Moved &m = g_movedParticles[n++];
                m.at = pos;
                memcpy(m.pos, pos, 12);
                memcpy(pos, out, 12);
            }
        }
        g_blendMs += Now() - t;
    }
    (second ? g_particleDraw2 : g_particleDraw)(manager, 0, info);
    for (int i = 0; i < n; i++) memcpy(g_movedParticles[i].at, g_movedParticles[i].pos, 12);
    g_blended += n;
}
static void __fastcall OnParticleDraw(BYTE *manager, int, void *info) { DrawParticles(manager, info, false); }
static void __fastcall OnParticleDraw2(BYTE *manager, int, void *info) { DrawParticles(manager, info, true); }

// Interface effects are updated even while time stands still, so our extra frames made them run too fast.
static void __fastcall OnParticleUpdate(BYTE *manager)
{
    static double last = -1000, advanced = -1000;
    double now = Now();
    if (!g_extraFrame) advanced = now;
    else if (now - advanced < 100 || now - last < Timing::kStockFrameMs - 1) return;
    last = now;
    g_particleUpdate(manager);
}

// ---- ground ----
//
// The game bakes the ground in pieces of 16x16 map squares: 32 pixels a square and 32 shades for pieces near the camera,
// 16 pixels for the others. We ask for 64 and 32 pixels and fill the textures ourselves, from the game's own squares.

static const DWORD kDxt1 = 0x31545844;
static void *(__fastcall *g_bakeGround)(BYTE *map, int, void *out, int x, int y, int squares, int pixels, DWORD format, int normals);
static int(__fastcall *g_fillGround)(void *texture, int, BYTE *map, int x, int y, int squares, int pixels, int normals);
static const Pixel *(__fastcall *g_groundSquare)(BYTE *map, int, int x, int y, int pixels, int normals, void *to, int pitch);
static IDirect3DTexture9 *(__fastcall *g_d3dTexture)(void *texture);
static Ground g_ground;
static CRITICAL_SECTION g_groundLock;

static void *__fastcall OnBakeNear(BYTE *map, int, void *out, int x, int y, int squares, int pixels, DWORD format, int normals)
{
    bool ours = squares == 16 && pixels == 32;
    if (!ours) { static bool said; if (!said) { said = true; g_log("ground: pieces of %d squares with %d pixels, left as they are", squares, pixels); } }
    return g_bakeGround(map, 0, out, x, y, squares, ours ? 64 : pixels, ours ? kDxt1 : format, normals);
}
static void *__fastcall OnBakeFar(BYTE *map, int, void *out, int x, int y, int squares, int pixels, DWORD format, int normals)
{
    return g_bakeGround(map, 0, out, x, y, squares, squares == 16 && pixels == 16 ? 32 : pixels, format, normals);
}

// Fills a DXT1 piece. Anything that isn't one of ours goes the game's way.
static int __fastcall OnFillGround(void *texture, int, BYTE *map, int x, int y, int squares, int pixels, int normals)
{
    IDirect3DTexture9 *t = g_d3dTexture(texture); D3DSURFACE_DESC d;
    if (squares != 16 || (pixels != 64 && pixels != 32) || normals || !t || FAILED(t->GetLevelDesc(0, &d)) || d.Width != (UINT)pixels * 16 || d.Height != d.Width || d.Format != D3DFMT_DXT1)
        return g_fillGround(texture, 0, map, x, y, squares, pixels, normals);
    double start = Now();
    EnterCriticalSection(&g_groundLock);
    Ground &g = g_ground; const int n = Ground::kSquare, rim = Ground::kRim, last = Ground::kSize - 1;
    for (int sy = -1; sy <= 16; sy++)
        for (int sx = -1; sx <= 16; sx++)
        {
            const Pixel *from = g_groundSquare(map, 0, x + sx, y + sy, n, 0, 0, 0);
            int x0 = sx < 0 ? n - rim : 0, x1 = sx > 15 ? rim : n, y0 = sy < 0 ? n - rim : 0, y1 = sy > 15 ? rim : n;
            for (int r = y0; r < y1; r++)
            {
                Pixel *to = g.in + (rim + sy * n + r) * Ground::kIn + rim + sx * n + x0;
                if (from) memcpy(to, from + r * n + x0, (x1 - x0) * 4); else memset(to, 0, (x1 - x0) * 4);
            }
        }
    // beyond the edge of the map: go on with the last pixels
    for (int i = 0; i < Ground::kIn * Ground::kIn; i++)
    {
        int px = i % Ground::kIn - rim, py = i / Ground::kIn - rim;
        if ((px >= 0 && px <= last && py >= 0 && py <= last) || g.in[i]) continue;
        px = px < 0 ? 0 : px > last ? last : px; py = py < 0 ? 0 : py > last ? last : py;
        g.in[i] = g.in[(py + rim) * Ground::kIn + px + rim];
    }
    g.Make(pixels == 64, (int)t->GetLevelCount(),
           [&](int level, BYTE **bits, int *pitch) { D3DLOCKED_RECT r; if (FAILED(t->LockRect(level, &r, 0, 0))) return false; *bits = (BYTE *)r.pBits; *pitch = r.Pitch; return true; },
           [&](int level) { t->UnlockRect(level); });
    LeaveCriticalSection(&g_groundLock);
    double ms = Now() - start;
    g_groundMade++; g_groundNear += pixels == 64; g_groundMs += ms; if (ms > g_groundMost) g_groundMost = ms;
    return d.Width;
}

// Trees and bushes share one big picture of at most 2048 pixels. With sharper pictures it has to be twice that.
// Here: esi -> the largest size.
extern "C" __declspec(naked) void OnSheetSize()
{
    __asm {
        shl dword ptr [esi], 1
        mov eax, 1000h
        cmp dword ptr [esi], eax
        jbe small_enough
        mov dword ptr [esi], eax
    small_enough:
        ret
    }
}

// ---- size of the interface ----

static float *g_filmScale;                          // how much the game stretches a film, across and down; then the inverse of both
static float *g_matrixPlain, *g_matrixScaled;       // place of the piece being drawn: as in the film, and for the screen
static void *g_filmReady;
static float g_hudKx = 1, g_hudKy = 1;              // g_hud.kx, .ky, or 1 where the original size stays
static float g_heroKx = 1, g_heroKy = 1;            // the same for the icons of the heroes
static float g_ringWide, g_ringHigh;                // size of a button around a building, as a part of the screen
static BYTE *g_askScale[2], *g_askInverse[2];       // places that ask for the scale and belong to the panel

static void HudSize()
{
    g_hudKx = g_hud.campaign ? 1 : g_hud.kx; g_hudKy = g_hud.campaign ? 1 : g_hud.ky;
    g_heroKx = g_hud.campaign ? 1 : g_hud.heroes * g_hud.shape; g_heroKy = g_hud.campaign ? 1 : g_hud.heroes;
    g_ringWide = 0.046875f * g_hud.kx; g_ringHigh = 0.0625f * g_hud.ky;         // 48 pixels at 1024x768
}

// A film has been read from the disk.
static void __cdecl FilmReady(BYTE *film, BYTE *table, BYTE **owner)
{
    BYTE *text = owner ? *owner : 0;
    const char *name = text ? (const char *)text + 8 : 0;
    g_hud.Measure(g_filmScale[0], g_filmScale[1]);
    bool was = g_hud.campaign, changed = g_hud.Film(name, film, table);
    HudSize();
    if (changed && g_hud.pieces) g_log("interface: %s, %u pieces and %u texts; panel %.0f%%, build menu %.0f%%, heroes %.0f%% of the original height, all %.0f%% as wide", name,
        g_hud.pieces, g_hud.texts, 100 * g_hud.ky, 100 * g_hud.bar, 100 * g_hud.heroes, 100 * g_hud.shape);
    else if (changed) g_log("interface: %s, %u texts", name, g_hud.texts);
    else if (was != g_hud.campaign) g_log("interface: original size on the map of the War of the Ring");
}

// (file, film, table, owner), all on the stack
extern "C" __declspec(naked) void OnFilmReady()
{
    __asm {
        pushad
        push dword ptr [esp + 48]
        push dword ptr [esp + 48]
        push dword ptr [esp + 48]
        call FilmReady
        add esp, 12
        popad
        jmp g_filmReady
    }
}

// The game makes a text. esi = the text, edi = what the film says about it. xmm1, xmm0 = scale of its box and letters.
extern "C" __declspec(naked) void OnTextMade()
{
    __asm {
        mov eax, g_filmScale
        movss xmm1, dword ptr [eax]
        movss xmm0, dword ptr [eax + 4]
        mov byte ptr [esi + 2Fh], 0                 // unused by the game: is it one of ours?
        mov eax, [edi + 48h]
        and eax, 0FFFh
        cmp eax, 5A5h
        je panel
        cmp eax, 5A6h
        jne done
        mulss xmm1, g_heroKx
        mulss xmm0, g_heroKy
        mov byte ptr [esi + 2Fh], 2
        ret
    panel:
        mulss xmm1, g_hudKx
        mulss xmm0, g_hudKy
        mov byte ptr [esi + 2Fh], 1
    done:
        ret
    }
}

// The game draws a text: where to? Ours are made in the right size already, so they must not be squeezed again.
static float *__fastcall TextMatrix(const BYTE *text)
{
    if (!text[0x2C]) return g_matrixScaled;
    if (!text[0x2F]) return g_matrixPlain;
    static float m[6];
    memcpy(m, g_matrixPlain, sizeof m);
    float kx = text[0x2F] == 2 ? g_heroKx : g_hudKx, ky = text[0x2F] == 2 ? g_heroKy : g_hudKy;
    m[0] /= kx; m[1] /= kx; m[2] /= ky; m[3] /= ky;
    return m;
}

extern "C" __declspec(naked) void OnTextDrawn()     // esi = the text; answers in eax
{
    __asm {
        push ecx
        push edx
        mov ecx, esi
        call TextMatrix
        pop edx
        pop ecx
        ret
    }
}

// Code of the game that works in pixels asks for the scale. In the panel, it is a smaller one.
static const float *__fastcall OnAskScale(void *)
{
    BYTE *from = (BYTE *)_ReturnAddress();
    if (from != g_askScale[0] && from != g_askScale[1]) return g_filmScale;
    static float s[2];
    s[0] = g_filmScale[0] * g_hudKx; s[1] = g_filmScale[1] * g_hudKy;
    return s;
}
static const float *__fastcall OnAskInverse(void *)
{
    BYTE *from = (BYTE *)_ReturnAddress();
    if (from != g_askInverse[0] && from != g_askInverse[1]) return g_filmScale + 2;
    static float s[2];
    s[0] = g_filmScale[2] / g_hudKx; s[1] = g_filmScale[3] / g_hudKy;
    return s;
}

// The game moves a signal on the minimap.
static int(__cdecl *g_moveSignal)(void *, DWORD, const char *, const void *, float *, float *);
static int __cdecl OnMoveSignal(void *films, DWORD level, const char *what, const void *which, float *x, float *y)
{
    g_hud.Signal(x, y);
    return g_moveSignal(films, level, what, which, x, y);
}

// ---- smooth edges ----
//
// The places where the game asks Direct3D for its pictures go through these (see edges.h), and so do the start and the end
// of drawing the world.

static IDirect3DDevice9 **g_edgeDevice;              // -> the game's device
static D3DCOLOR g_clearColor;                        // what the game cleared its picture to in this frame
static bool(__cdecl *g_beginFrame)(int, int, const float *, float);
static void(__fastcall *g_worldDone)(void *);

static HRESULT __stdcall OnSetTarget(IDirect3DDevice9 *d, DWORD i, IDirect3DSurface9 *s) { return g_edges.SetTarget(d, i, s); }
static HRESULT __stdcall OnGetTarget(IDirect3DDevice9 *d, DWORD i, IDirect3DSurface9 **s) { return g_edges.GetTarget(d, i, s); }
static HRESULT __stdcall OnSetDepth(IDirect3DDevice9 *d, IDirect3DSurface9 *s) { return g_edges.SetDepth(d, s); }
static HRESULT __stdcall OnGetDepth(IDirect3DDevice9 *d, IDirect3DSurface9 **s) { return g_edges.GetDepth(d, s); }
static HRESULT __stdcall OnCopyPicture(IDirect3DDevice9 *d, IDirect3DSurface9 *a, const RECT *ar, IDirect3DSurface9 *b, const RECT *br, D3DTEXTUREFILTERTYPE f) { return g_edges.Copy(d, a, ar, b, br, f); }
static HRESULT __stdcall OnResetDevice(IDirect3DDevice9 *d, D3DPRESENT_PARAMETERS *p) { g_edges.Free(); return d->Reset(p); }
static void __cdecl OnReleaseDevice() { g_edges.Free(); (*g_edgeDevice)->Release(); }

static bool __cdecl OnBeginFrame(int clear, int clearDepth, const float *rgb, float alpha)
{
    auto part = [](float v) { int i = (int)(v * 255); return (DWORD)(i < 0 ? 0 : i > 255 ? 255 : i); };
    g_clearColor = part(alpha) << 24 | part(rgb[0]) << 16 | part(rgb[1]) << 8 | part(rgb[2]);
    return g_beginFrame(clear, clearDepth, rgb, alpha);
}

static void __fastcall OnDrawWorld(void *display)    // a battle; ends in OnWorldDone
{
    g_edges.Begin(*g_edgeDevice, g_clearColor);
    (*(void(__fastcall ***)(void *))display)[0x98 / 4](display);
}

static void __fastcall OnWorldDone(void *timer)
{
    g_edges.End(*g_edgeDevice);
    g_worldDone(timer);
}

static void __fastcall OnDrawMap(void *map)          // the map of the War of the Ring
{
    g_edges.Begin(*g_edgeDevice, g_clearColor);
    (*(void(__fastcall ***)(void *))map)[0x20 / 4](map);
    g_edges.End(*g_edgeDevice);
}

// ---- play over Steam ----
//
// All of the game's LAN traffic goes through one small class. These stand where it calls Windows (see steamlan.h).

static int __stdcall OnBind(SOCKET s, const sockaddr *a, int n) { return g_steam.Bind(s, a, n); }
static int __stdcall OnSocketName(SOCKET s, sockaddr *a, int *n) { return g_steam.Name(s, a, n); }
static int __stdcall OnSendTo(SOCKET s, const char *b, int n, int f, const sockaddr *a, int an) { return g_steam.Send(s, b, n, f, a, an); }
static int __stdcall OnReceiveFrom(SOCKET s, char *b, int n, int f, sockaddr *a, int *an) { return g_steam.Receive(s, b, n, f, a, an); }
static int __stdcall OnEmptySocket(SOCKET s, char *b, int n, int f, sockaddr *a, int *an) { g_steam.Close(s); return recvfrom(s, b, n, f, a, an); }     // just before it is closed

// The main menu: Multiplayer, ONLINE led to EA's servers, which are gone. It reads STEAM now and opens the LAN menu over Steam.
// NETWORK opens the same menu on the real network. Without these buttons (not found), the LAN menu always asks Steam.
extern "C" { bool g_viaSteam = true, g_steamButton; void(__fastcall *g_openLan)(void *, int, void *); }       // extern "C": also used by the test
extern "C" void __fastcall OnSteamButton(void *menu, int, void *arg) { g_viaSteam = true; g_openLan(menu, 0, arg); }
extern "C" void __fastcall OnNetworkButton(void *menu, int, void *arg) { g_viaSteam = false; g_openLan(menu, 0, arg); }

// The game looks up the text for a button ("$Online" in the film is "APT:Online" in its text file).
// A text or a name is one pointer to a block; the characters begin 8 bytes into it.
typedef char *Text;
extern "C" { void(__fastcall *g_copyText)(Text *, int, const Text *), (__fastcall *g_setText)(Text *, int, const wchar_t *), (__fastcall *g_freeText)(Text *); }
static void __cdecl OnLabel(Text *text, const Text *found, const Text *name)
{
    g_copyText(text, 0, found);
    if (g_steamButton && *name && !strcmp(*name + 8, "APT:Online")) g_setText(text, 0, L"STEAM");
}
extern "C" __declspec(naked) void OnLabelEntry()        // in place of text->operator=(found); the name is at esi + 4
{
    __asm {
        lea eax, [esi + 4]
        push eax
        push dword ptr [esp + 8]
        push ecx
        call OnLabel
        add esp, 12
        ret 4
    }
}

// Lines in the chat of the LAN menu, where the game writes its own messages, too.
extern "C" { BYTE **g_lan; DWORD *g_lineColour; void(__cdecl *g_addLine)(int, const Text *, DWORD); int g_told; double g_tellAt; }         // g_told: number of friends in the last line, -1 = nothing said yet, -2 = no Steam, -3 = we are administrator
static void Tell(const wchar_t *s) { Text t = 0; g_setText(&t, 0, s); g_addLine(1, &t, *g_lineColour); g_freeText(&t); }
extern "C" void TellAboutSteam(double now, int n)     // n = friends we are connected with
{
    if (!g_viaSteam || !g_tellAt || now < g_tellAt) return;
    BYTE *lan = *g_lan;
    if (!lan || *(void **)(lan + 0x44)) return;     // the menu is closed, or we are in a game already
    if (g_told == -3) { Tell(L"Steam: not connected, because the game runs as administrator. Turn off Windows XP mode for the game."); g_tellAt = 0; return; }
    if (g_told == -2) { Tell(L"Steam: not connected. Start Steam and sign in, then leave this menu and choose STEAM again."); g_tellAt = 0; return; }
    if (n == g_told) return;
    wchar_t s[120];
    if (n) wsprintfW(s, n == 1 ? L"Steam: connected with 1 friend." : L"Steam: connected with %d friends.", n);
    else lstrcpyW(s, g_told > 0 ? L"Steam: your friends have left." : L"Steam: ready. Waiting for friends who choose STEAM in their game, too.");
    Tell(s); g_told = n; g_tellAt = now + 1000;
}

// The LAN menu is opened and the game has chosen its address.
static bool(__fastcall *g_setLanAddress)(void *, int, DWORD);
static bool __fastcall OnSetLanAddress(void *lan, int, DWORD ip)
{
    if (g_viaSteam)
    {
        bool good = g_steam.Open();
        if (good) ip = g_steam.Address();
        g_told = good ? -1 : SteamLan::Admin() ? -3 : -2; g_tellAt = Now() + 1000;       // the chat isn't there yet
    }
    return g_setLanAddress(lan, 0, ip);
}

// ---- right mouse button ----
//
// The game scrolls the map while the right button is down and the mouse moves more than 15 pixels. That is nothing on a
// large screen: a hand that is already on its way back while it sends a unit off took the map along. So a quick click
// is only an order, and scrolling starts after holding the button for a moment.

static const double kQuickClickMs = 250;
static double g_rightSince;                         // when the right button went down, 0 = it is up

static void RightButton(double now)                 // once per drawn frame
{
    bool down = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;
    if (!down) g_rightSince = 0;
    else if (!g_rightSince) { g_rightSince = now; g_orders++; }
}

static bool(__fastcall *g_isDrag)(BYTE *mouse, int, const POINT *from, const POINT *to);
static bool __fastcall OnRightDrag(BYTE *mouse, int, const POINT *from, const POINT *to)
{
    if (!g_isDrag(mouse, 0, from, to)) return false;
    static double last;
    if (g_rightSince && Now() - g_rightSince < kQuickClickMs) { if (last != g_rightSince) { last = g_rightSince; g_quickClicks++; } return false; }
    g_rightScrolls++;
    return true;
}

// Every time the game itself sends the camera somewhere, the log says from where that was asked for.
static DWORD(__fastcall *g_lookAt)(BYTE *view, int, const float *at);
static DWORD __fastcall OnLookAt(BYTE *view, int, const float *at)
{
    static int lines;
    const float *pos = (const float *)(view + 0x0C);
    if (at && lines < 200) { lines++; g_log("camera: the game jumps %.0f away, asked for at %08X", hypotf(at[0] - pos[0], at[1] - pos[1]), (DWORD)_ReturnAddress()); }
    return g_lookAt(view, 0, at);
}

// ---- dynamic camera ----

static BYTE **g_view, **g_ui, **g_logic;            // -> the game's camera, in-game interface and game logic
static BYTE **g_windows, **g_mouse;                 // -> the game's window manager and mouse
static float g_look[12];                            // the camera's matrix, as last set
static void(__fastcall *g_buildCamera)(BYTE *view, int, float *matrix);
// Is the cursor over the game's buttons, the minimap and so on? The same test the game does before it lets you
// point at a unit: the topmost window there, or one it lies in, isn't see-through.
static bool OverButtons()
{
    BYTE *windows = *g_windows, *mouse = *g_mouse;
    if (!windows || !mouse) return false;
    const int *at = (const int *)(mouse + 0x4F0C);
    BYTE *w = ((BYTE *(__fastcall *)(BYTE *, int, int, int, int))(*(void ***)windows)[0x134 / 4])(windows, 0, at[0], at[1], 0);
    for (int i = 0; w && i < 50; i++, w = *(BYTE **)(w + 0x200))                // the window it lies in
    {
        if (((bool(__fastcall *)(BYTE *))(*(void ***)w)[0x18 / 4])(w)) return true;             // the minimap
        if (!(*(DWORD *)(w + 8) & (0x10000 | 0x200))) return true;
    }
    return false;
}

// Is the game moving the camera itself (film scenes, its own camera lock)?
static bool GameMovesCamera(const BYTE *view)
{
    return *(DWORD *)(view + 0x2354) || view[0x1DC] || view[0x204] || view[0x228] || view[0x27C] || view[0x27D];
}

// Once per drawn frame, before the camera is set. Returns whether it has to be set again.
static bool __fastcall CameraTick(BYTE *view)
{
    BYTE *ui = *g_ui, *logic = *g_logic;
    if (view != *g_view || !ui || !logic) return false;
    int mode = *(int *)(logic + 0x110);
    bool paused = logic[0x124] != 0;                                            // paused: leave everything as it is
    bool player = !paused && ui[0x15] && ui[0x16] && mode != 4 && mode != 6;               // not in the main menu or a film scene
    float ms = (float)g_time.dt;
    if (ms > 50) ms = 50;

    static float nx, ny;
    bool button = false;
    HWND window = GetForegroundWindow();
    DWORD process = 0;
    if (window) GetWindowThreadProcessId(window, &process);
    if (process == GetCurrentProcessId())
    {
        POINT c; RECT r;
        if (GetCursorPos(&c) && ScreenToClient(window, &c) && GetClientRect(window, &r) && r.right > 0 && r.bottom > 0)
        {
            nx = 2.0f * c.x / r.right - 1; ny = 1 - 2.0f * c.y / r.bottom;
            nx = nx < -1 ? -1 : nx > 1 ? 1 : nx; ny = ny < -1 ? -1 : ny > 1 ? 1 : ny;
        }
        button = ((GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON) | GetAsyncKeyState(VK_MBUTTON)) & 0x8000) != 0;
    }

    bool changed = false, buttons = player && OverButtons();
    static double ordered;
    if (player && !buttons && g_rightSince && g_rightSince != ordered) { ordered = g_rightSince; g_camera.Order(nx, ny); }
    float mx, my, *pos = (float *)(view + 0x0C);
    if (g_camera.Step(ms, player && !GameMovesCamera(view), nx, ny, buttons, button, &mx, &my)
        && g_camera.OnGround(g_look, pos[0], pos[1], *(float *)(view + 0x6C), mx, my, &mx, &my))
    {
        pos[0] += mx; pos[1] += my;                                             // the game keeps it inside the map
        changed = true;
        g_pushFrames++;
    }
    if (buttons) g_buttonFrames++;
    if (player && nx < -0.6f && ny < -0.5f) { g_cornerFrames++; g_cornerButtons += buttons; }
    if (player && *(float *)(view + 0x40) > g_highest) g_highest = *(float *)(view + 0x40);
    return changed && !paused;
}

// "Does the camera have to be set again?" Here: ebx = view + B4h, byte [ebp-0Dh] = the game's own answer.
extern "C" __declspec(naked) void OnCameraTick()
{
    __asm {
        movzx eax, byte ptr [ebp - 0Dh]
        or al, byte ptr [ebx + 2385h]
        push eax
        lea ecx, [ebx - 0B4h]
        call CameraTick
        pop ecx
        or al, cl                                   // zero = no
        ret
    }
}

// The game has worked out the camera's matrix: remember it, it tells us where "right" and "up" are on the ground.
static void __fastcall OnBuildCamera(BYTE *view, int, float *m)
{
    g_buildCamera(view, 0, m);
    if (view == *g_view) memcpy(g_look, m, sizeof g_look);
}

// The player zooms out: how high may the camera go? Only for the player's own zooming. Film scenes and the height
// a game starts with keep the original limit. Here: edi = the camera's limits, the answer goes into st(0).
extern "C" { float g_zoomOut = 1; }
extern "C" __declspec(naked) void OnHighest()
{
    __asm {
        mov eax, [edi]
        mov ecx, edi
        call dword ptr [eax + 4]
        fmul g_zoomOut
        ret
    }
}

// A unit hands its animation frame to its model. Only counted, nothing is changed.
static __declspec(naked) void OnHandOver()
{
    __asm {
        push ecx
        call OnUnitFrame
        pop ecx
        jmp g_handOver
    }
}

// ---- finding and changing code -----------------------------------------------------------------------

struct Image { BYTE *base, *text, *textEnd, *rdata, *rdataEnd; };

static bool ReadImage(BYTE *base, Image *im)
{
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    IMAGE_NT_HEADERS32 *nt = (IMAGE_NT_HEADERS32 *)(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_I386) return false;
    IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt);
    memset(im, 0, sizeof *im);
    im->base = base;
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++, s++)
    {
        BYTE *b = base + s->VirtualAddress;
        DWORD size = s->SizeOfRawData < s->Misc.VirtualSize ? s->SizeOfRawData : s->Misc.VirtualSize;
        if (!memcmp(s->Name, ".text\0\0", 8)) { im->text = b; im->textEnd = b + size; }
        if (!memcmp(s->Name, ".rdata\0", 8)) { im->rdata = b; im->rdataEnd = b + size; }
    }
    return im->text && im->rdata;
}

// "8B 4E ?? 83": the only match in [from, to), or null. *count gets the number of matches (stops at 2).
static BYTE *Find(BYTE *from, BYTE *to, const char *pattern, int *count)
{
    BYTE want[96]; bool any[96]; int n = 0;
    for (const char *p = pattern; *p && n < 96;)
    {
        if (*p == ' ') { p++; continue; }
        any[n] = *p == '?';
        int v = 0;
        for (int k = 0; k < 2; k++) { char c = *p++; v = v * 16 + (c == '?' ? 0 : c <= '9' ? c - '0' : (c | 32) - 'a' + 10); }
        want[n++] = (BYTE)v;
    }
    BYTE *hit = 0;
    *count = 0;
    for (BYTE *b = from; b + n <= to; b++)
    {
        if (*b != want[0]) continue;                // patterns never start with ??
        int k = 1;
        while (k < n && (any[k] || b[k] == want[k])) k++;
        if (k < n) continue;
        if (++*count > 1) return 0;
        hit = b;
    }
    return hit;
}

static DWORD U32(const BYTE *p) { DWORD v; memcpy(&v, p, 4); return v; }
static BYTE *CallTarget(const BYTE *call) { return (BYTE *)call + 5 + (int)U32(call + 1); }

static bool Write(void *at, const void *bytes, DWORD n)
{
    DWORD old;
    if (!VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &old)) return false;
    memcpy(at, bytes, n);
    VirtualProtect(at, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, n);
    return true;
}

struct Code                                          // a few bytes of new code for a place in the game
{
    BYTE b[32]; DWORD n = 0; BYTE *at;
    explicit Code(BYTE *where) : at(where) {}
    Code &Raw(std::initializer_list<int> v) { for (int x : v) b[n++] = (BYTE)x; return *this; }
    Code &Rel(int op, const void *target) { b[n++] = (BYTE)op; DWORD r = (DWORD)target - (DWORD)(at + n + 4); memcpy(b + n, &r, 4); n += 4; return *this; }
    Code &Pad(DWORD size) { while (n < size) b[n++] = 0x90; return *this; }
    bool Put() { return Write(at, b, n); }
};

static const char *kAdvance = "8B 4E 34 83 F9 06 75 ?? 80 7E 40 00 74 ?? A1 ?? ?? ?? ?? 99 F7 3D ?? ?? ?? ?? C6 46 40 00 89 46 38 8D 41 01 89 46 34";

bool LooksLikeGame(BYTE *base)
{
    Image im; int c;
    return ReadImage(base, &im) && Find(im.text, im.textEnd, kAdvance, &c);
}

bool InstallPatches(BYTE *base, double fps, const Options &opt, LogFn log)
{
    const wchar_t *uiPack = opt.uiPack;
    g_log = log;
    Image im;
    if (!ReadImage(base, &im)) { log("not a 32-bit program"); return false; }
    bool ok = true;
    auto need = [&](const char *name, const char *pattern, BYTE *from = 0, BYTE *to = 0) -> BYTE * {
        int c; BYTE *p = Find(from ? from : im.text, to ? to : im.textEnd, pattern, &c);
        log("  %-22s %s", name, p ? "found" : c ? "NOT UNIQUE" : "NOT FOUND");
        if (!p) ok = false; else log("    at %08X", (DWORD)p);
        return p;
    };

    log("core places:");
    BYTE *advance = need("next phase", kAdvance);
    BYTE *frame   = need("engine update", "8A D8 8B 06 8B CE FF 90 9C 00 00 00 84 DB A1 ?? ?? ?? ?? 74 ?? C6 80 C8 00 00 00 00");
    BYTE *blend   = need("blend fraction", "F3 0F 2A 49 38 F3 0F 2A 41 34 F3 0F 5E C1 0F 57 C9 0F 2F C8 F3 0F 11 41 3C");
    BYTE *first   = need("first phase check", "A1 ?? ?? ?? ?? 99 F7 3D ?? ?? ?? ?? 56 6A 06 8B F0 58 3B F0 7D ?? 99 F7 FE 33 D2 5E 39 41 34 0F 94 C2 8A C2 C3 33 C0 83 79 34 01 5E 0F 94 C0 C3");
    BYTE *network = need("network check", "56 8B F1 8B 0D ?? ?? ?? ?? 85 C9 74 ?? F3 0F 10 05 ?? ?? ?? ?? 0F 2F 05 ?? ?? ?? ?? 77 ?? 8B 46 34 83 F8 01 74 ?? 3B 46 38");
    BYTE *limiter = need("frame limiter", "38 1D ?? ?? ?? ?? 74 ?? FF 15 ?? ?? ?? ?? DB 46 0C 8B F8 D8 0D ?? ?? ?? ?? D8 3D ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B F0 8B CF 2B 0D");
    BYTE *limEnd  = limiter ? need("frame limiter end", "8B 75 ?? 89 3D ?? ?? ?? ?? EB", limiter, limiter + 0x90) : 0;
    BYTE *clock   = need("animation clock", "A1 ?? ?? ?? ?? 0F AF C6 01 05 ?? ?? ?? ?? FF 35 ?? ?? ?? ?? E8 ?? ?? ?? ?? F6 05");
    if (!ok) { log("a core place is missing: nothing was changed, the game runs as normal"); return false; }

    // Do the places agree with each other?
    BYTE *renderRate = (BYTE *)U32(advance + 15), *logicRate = (BYTE *)U32(advance + 22);
    auto same = [&](const char *what, bool good) { if (!good) { log("  unexpected: %s", what); ok = false; } };
    same("render rate is not 30", U32(renderRate) == 30);
    same("logic rate is not 5", U32(logicRate) == 5);
    same("first phase check uses other rates", U32(first + 1) == (DWORD)renderRate && U32(first + 8) == (DWORD)logicRate);
    same("network factor differs", U32(network + 24) == U32(limiter + 21));
    same("frame limiter end", U32(limEnd + 5) == U32(limiter + 42));
    same("animation clock", U32(clock + 10) == U32(clock + 16));
    same("frame length is not 33", U32((BYTE *)U32(clock + 1)) == 33 || U32((BYTE *)U32(clock + 1)) == 0);
    same("blend function", blend != 0);
    if (!ok) { log("nothing was changed, the game runs as normal"); return false; }

    g_client    = (BYTE **)U32(frame + 15);
    g_network   = (void **)U32(network + 5);
    g_netFactor = (float *)U32(network + 24);
    g_limiterOn = (BYTE *)U32(limiter + 2);
    g_frameMs   = (int *)U32(clock + 1);
    g_syncTime  = (DWORD *)U32(clock + 10);
    QueryPerformanceFrequency(&g_qpf);
    QueryPerformanceCounter(&g_qpc0);
    g_time = Timing();
    g_time.targetMs = 1000.0 / fps;

    // push eax / push esi / call / add esp,8 / mov bl,al   (12 bytes, exactly what was there)
    Code(frame).Raw({0x50, 0x56}).Rel(0xE8, OnEngineUpdate).Raw({0x83, 0xC4, 0x08, 0x8A, 0xD8}).Put();
    // call / mov edi,eax / jmp end
    Code(limiter + 8).Rel(0xE8, OnFrameLimiter).Raw({0x8B, 0xF8}).Rel(0xE9, limEnd).Put();
    // push esi / call / add esp,4, then on to the game's own "push clock / call sync"
    Code(clock).Raw({0x56}).Rel(0xE8, OnAnimationClock).Raw({0x83, 0xC4, 0x04}).Pad(14).Put();
    Code(first).Rel(0xE9, OnIsFirstPhase).Put();
    log("core: on, %.0f fps", fps);

    // ---- optional: each one stands alone ----
    log("extras:");
    int c;
    BYTE *scroll = Find(im.text, im.textEnd, "55 8B EC 83 EC 64 A1 ?? ?? ?? ?? 80 B8 C0 00 00 00 00 53 8B D9 74 06 80 7B 44 00 75 09 80 BB 01 25 00 00 00", &c);
    DWORD *slot = 0; int slots = 0;
    if (scroll) for (DWORD *p = (DWORD *)im.rdata; (BYTE *)(p + 1) <= im.rdataEnd; p++) if (*p == (DWORD)scroll) { slot = p; slots++; }
    if (slots == 1)
    {
        g_scrollBy = (DWORD)scroll; DWORD to = (DWORD)OnScrollBy; Write(slot, &to, 4);
        BYTE *look = (BYTE *)slot[-2];              // "look at this place", two before it
        if (look > im.text && look + 64 < im.textEnd && !memcmp(look, "\x55\x8D\x6C\x24\x8C\x81\xEC\xD0\x00\x00\x00\x53\x56\x8B\x75\x7C", 16))
        {
            g_lookAt = (DWORD(__fastcall *)(BYTE *, int, const float *))look;
            to = (DWORD)OnLookAt; Write(slot - 2, &to, 4);
        }
    }
    log("  camera scrolling       %s", slots == 1 ? "on" : "NOT FOUND");

    BYTE *loop = Find(im.text, im.textEnd, "83 C3 03 3B 1F 74 ?? 53 FF 75 EC 8B CE E8 ?? ?? ?? ?? 89 1F FF 45 EC 83 C7 08 83 7D EC 14", &c), *jump = 0;
    int jumps = 0;
    if (loop)
        for (BYTE *p = im.text; p + 16 < im.textEnd; p++)
            if (p[0] == 0x8B && p[1] == 0x0D && p[6] == 0x85 && p[7] == 0xC9 && p[8] == 0x74 && p[9] == 0x05 && p[10] == 0xE9 && p[15] == 0xC3)
            {
                BYTE *t = CallTarget(p + 10);
                if (t <= loop && loop < t + 0x600) { jump = p + 10; jumps++; }
            }
    if (jumps == 1) { g_spellUpdate = (DWORD)CallTarget(jump); Code(jump).Rel(0xE9, OnSpellMenu).Put(); }
    log("  spell menu             %s", jumps == 1 ? "on" : "NOT FOUND");

    BYTE *z1 = Find(im.text, im.textEnd, "D9 45 E0 51 D8 0D ?? ?? ?? ?? 51 D9 55 E4 DD 1C 24", &c);
    BYTE *z2 = Find(im.text, im.textEnd, "D9 45 E4 51 D8 0D ?? ?? ?? ?? 51 D9 55 EC DD 1C 24", &c);
    bool zoom = z1 && z2 && U32(z1 + 6) == U32(z2 + 6) && fabsf(*(float *)U32(z1 + 6) - 0.08f) < 1e-6f;
    if (zoom) { DWORD v = (DWORD)&g_zoomStep; Write(z1 + 6, &v, 4); Write(z2 + 6, &v, 4); }
    log("  camera zoom            %s", zoom ? "on" : "NOT FOUND");

    BYTE *sh = Find(im.text, im.textEnd, "F3 0F 10 43 74 F3 0F 59 05 ?? ?? ?? ?? F3 0F 11 43 74 0F 57 C0", &c);
    bool shake = sh && *(float *)U32(sh + 9) == 0.75f;
    if (shake) { DWORD v = (DWORD)&g_shakeKeep; Write(sh + 9, &v, 4); }
    log("  camera shake           %s", shake ? "on" : "NOT FOUND");

    {
        // fmul [settings+AB0h], twice: how fast the camera's height follows the ground
        BYTE *a1 = Find(im.text, im.textEnd, "D9 45 E8 A1 ?? ?? ?? ?? D8 63 88 51 51 D8 88 B0 0A 00 00 D9 55 E0", &c);
        BYTE *a2 = Find(im.text, im.textEnd, "D9 43 88 A1 ?? ?? ?? ?? D8 65 E8 51 51 D8 88 B0 0A 00 00 D9 55 E0", &c);
        bool good = a1 && a2 && U32(a1 + 4) == U32(a2 + 4);
        if (good)
        {
            g_settings = (BYTE **)U32(a1 + 4);
            DWORD v = (DWORD)&g_adjust;
            for (BYTE *at : {a1 + 13, a2 + 13}) Code(at).Raw({0xD8, 0x0D, (int)(v & 255), (int)(v >> 8 & 255), (int)(v >> 16 & 255), (int)(v >> 24)}).Put();
        }
        log("  camera height          %s", good ? "on" : "NOT FOUND");
    }

    g_holdMouse = opt.holdMouse;
    log("  mouse stays inside     %s", opt.holdMouse ? "on" : "off in the settings");

    if (opt.hudSize >= 1) log("  smaller interface      off in the settings");
    else
    {
        g_hud = Hud(); g_hud.size = opt.hudSize; g_hud.bar = opt.hudBar; g_hud.heroes = opt.hudHeroes;
        auto find = [&](const char *p) { int n; return Find(im.text, im.textEnd, p, &n); };
        BYTE *ready = find("56 50 51 51 8D 45 0C 8B CC 89 65 F4 50 E8 ?? ?? ?? ?? E8 ?? ?? ?? ?? 83 C4 10 8D 4D FC E8");
        BYTE *made = find("F3 0F 10 0D ?? ?? ?? ?? F3 0F 10 05 ?? ?? ?? ?? 0F 2F C1 0F 28 D1 77 03 0F 28 D0");
        BYTE *drawn = find("80 7E 2C 00 B8 ?? ?? ?? ?? 75 05 B8 ?? ?? ?? ?? F3 0F 10 46 10 F3 0F 59 40 08");
        BYTE *fonts = find("FF 50 3C F3 0F 10 40 04 0F 2F 00 76 06 F3 0F 10 00 EB 05 F3 0F 10 40 04 8A 47 08");  // help: letters
        BYTE *icons = find("FF 50 3C 83 7E 30 00 8B 7D 08");                                                    // help: pictures
        BYTE *help = find("FF 50 40 F3 0F 2A C7 F3 0F 59 40 04 8B 46 08");                                      // help: height
        BYTE *glow = find("FF 50 40 F3 0F 10 48 04 F3 0F 10 00 8B 45 F0 51 51");                                // glow around a button
        BYTE *ping = find("FF 70 5C F3 0F 11 45 F8 FF 35 ?? ?? ?? ?? E8 ?? ?? ?? ?? 83 C4 18 5F");              // new signal on the minimap
        BYTE *pings = find("FF 70 5C F3 0F 11 45 F8 FF 35 ?? ?? ?? ?? E8 ?? ?? ?? ?? 83 C4 18 F3 0F 10 45 08"); // ... and one that moves
        BYTE *wide = find("D8 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 89 46 14 8B 0D"), *high = find("D8 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? DB 46 14 89 46 18");
        BYTE *scale = made ? (BYTE *)U32(made + 4) : 0, *thunk = 0;
        // "give me the scale": mov eax,scale / ret / mov eax,inverse / ret, each behind a jump that is in the function table
        if (scale && U32(made + 12) == (DWORD)scale + 4)
            for (BYTE *b = im.text; b + 12 < im.textEnd; b++)
                if (*b == 0xB8 && U32(b + 1) == (DWORD)scale && b[5] == 0xC3 && b[6] == 0xB8 && U32(b + 7) == (DWORD)scale + 8 && b[11] == 0xC3)
                {
                    for (BYTE *j = im.text; j + 10 < im.textEnd && !thunk; j++)
                        if (*j == 0xE9 && CallTarget(j) == b && j[5] == 0xE9 && CallTarget(j + 5) == b + 6) thunk = j;
                    break;
                }
        DWORD *slot = 0; int slots = 0;
        if (thunk) for (DWORD *d = (DWORD *)im.rdata; (BYTE *)(d + 2) <= im.rdataEnd; d++) if (d[0] == (DWORD)thunk && d[1] == (DWORD)thunk + 5) { slot = d; slots++; }
        auto constant = [&](BYTE *at) { BYTE *p = at ? (BYTE *)U32(at + 2) : 0; return p >= im.rdata && p + 4 <= im.rdataEnd ? *(float *)p : 0; };
        bool good = ready && made && drawn && fonts && icons && help && glow && ping && pings && slots == 1
            && CallTarget(ping + 14) == CallTarget(pings + 14)
            && constant(wide) == 0.046875f && constant(high) == 0.0625f;
        if (good)
        {
            g_filmScale = (float *)scale; g_matrixPlain = (float *)U32(drawn + 5); g_matrixScaled = (float *)U32(drawn + 12);
            g_filmReady = CallTarget(ready + 18);
            g_askScale[0] = fonts + 3; g_askScale[1] = icons + 3;
            g_askInverse[0] = help + 3; g_askInverse[1] = glow + 3;
            g_moveSignal = (int(__cdecl *)(void *, DWORD, const char *, const void *, float *, float *))CallTarget(ping + 14);
            Code(ping + 14).Rel(0xE8, OnMoveSignal).Put(); Code(pings + 14).Rel(0xE8, OnMoveSignal).Put();
            g_hud.Measure(1, 1); HudSize();                                     // until the first film
            Code(ready + 18).Rel(0xE8, OnFilmReady).Put();
            Code(made).Rel(0xE8, OnTextMade).Pad(16).Put();
            Code(drawn).Rel(0xE8, OnTextDrawn).Pad(16).Put();
            DWORD to[2] = {(DWORD)OnAskScale, (DWORD)OnAskInverse}; Write(slot, to, 8);
            DWORD w = (DWORD)&g_ringWide, h = (DWORD)&g_ringHigh; Write(wide + 2, &w, 4); Write(high + 2, &h, 4);
        }
        log("  smaller interface      %s", good ? "on" : "NOT FOUND");
    }

    if (opt.smoothEdges < 2) log("  smooth edges           off in the settings");
    else
    {
        auto find = [&](const char *p) { int n; BYTE *at = Find(im.text, im.textEnd, p, &n); return n == 1 ? at : 0; };
        BYTE *begin = find("A1 ?? ?? ?? ?? D9 80 E8 37 00 00 51 D9 1C 24 8D 46 20 50 33 FF 47 57 57 E8");
        BYTE *world = find("8B 06 8B CE FF 90 98 00 00 00 8B 0D ?? ?? ?? ?? 3B CB 74 0F A1 ?? ?? ?? ?? 38 58 62 74 05 E8 ?? ?? ?? ?? 8D 8D A8 FE FF FF 88 5D FC E8");
        BYTE *map = find("8B 01 FF 50 20 A1 ?? ?? ?? ?? 83 78 14 02");
        BYTE *reset = find("A1 ?? ?? ?? ?? 8B 10 68 ?? ?? ?? ?? 50 FF 52 40 BF 01 00 00 00");
        BYTE *gone = find("A1 ?? ?? ?? ?? 8B 08 50 FF 51 08 5E 89 3D ?? ?? ?? ?? 5B 5F");
        BYTE *blur = find("FF 75 7C 8B 45 30 8B 08 57 50 FF 91 94 00 00 00");                                   // glow, second step
        BYTE *look = find("8B 35 ?? ?? ?? ?? 57 33 FF 3B F7 89 7D F8 89 7D FC 89 7D F4 0F 84 E8 00 00 00 8B 06 8D 4D F8 51 57 56 FF 90 98 00 00 00");   // reads a piece of the picture
        BYTE *shine = find("89 45 F4 89 45 F0 8B 07 57 FF 90 88 00 00 00"), *copy = find("C7 44 24 20 01 00 00 00 FF 91 88 00 00 00 83");
        DWORD dev = reset ? U32(reset + 1) : 0;
        bool good = begin && world && map && reset && gone && blur && look && shine && copy && U32(gone + 1) == dev && U32(gone + 14) == dev && U32(look + 2) == dev
            && look[0x92] == 0xFF && look[0x93] == 0x91 && U32(look + 0x94) == 0x88;
        // All other places: "call [reg+slot]" shortly after the device was loaded. We know how many there are.
        struct { DWORD slot; void *ours; int expected; BYTE *at[6]; int n; } calls[] = {
            {0x94, (void *)OnSetTarget, 4}, {0x98, (void *)OnGetTarget, 3}, {0x9C, (void *)OnSetDepth, 4}, {0xA0, (void *)OnGetDepth, 4}, {0x88, (void *)OnCopyPicture, 1}};
        if (good) for (auto &k : calls)
        {
            for (BYTE *b = im.text + 32; b + 6 < im.textEnd; b++)
            {
                if (b[0] != 0xFF || b[1] < 0x90 || b[1] > 0x97 || U32(b + 2) != k.slot) continue;
                bool ours = false;
                for (BYTE *q = b - 30; q + 4 <= b; q++) ours = ours || U32(q) == dev;
                if (ours) { if (k.n < 6) k.at[k.n] = b; k.n++; }
            }
            good = good && k.n == k.expected;
        }
        if (good)
        {
            g_edges.wanted = opt.smoothEdges >= 8 ? 8 : opt.smoothEdges >= 4 ? 4 : 2; g_edges.log = log;
            g_edgeDevice = (IDirect3DDevice9 **)dev;
            g_beginFrame = (bool(__cdecl *)(int, int, const float *, float))CallTarget(begin + 24);
            g_worldDone = (void(__fastcall *)(void *))CallTarget(world + 0x2C);
            for (auto &k : calls) for (int i = 0; i < k.n; i++) Code(k.at[i]).Rel(0xE8, k.ours).Pad(6).Put();
            Code(blur + 10).Rel(0xE8, OnSetTarget).Pad(6).Put();
            Code(look + 34).Rel(0xE8, OnGetTarget).Pad(6).Put(); Code(look + 0x92).Rel(0xE8, OnCopyPicture).Pad(6).Put();
            Code(shine + 9).Rel(0xE8, OnCopyPicture).Pad(6).Put(); Code(copy + 8).Rel(0xE8, OnCopyPicture).Pad(6).Put();
            DWORD params = U32(reset + 8);
            Code(reset + 5).Raw({0x68, (int)(params & 255), (int)(params >> 8 & 255), (int)(params >> 16 & 255), (int)(params >> 24), 0x50}).Rel(0xE8, OnResetDevice).Put();
            Code(gone).Rel(0xE8, OnReleaseDevice).Pad(11).Put();
            Code(begin + 24).Rel(0xE8, OnBeginFrame).Put();
            Code(world + 4).Rel(0xE8, OnDrawWorld).Pad(6).Put(); Code(world + 0x2C).Rel(0xE8, OnWorldDone).Put();
            Code(map).Rel(0xE8, OnDrawMap).Put();
        }
        log("  smooth edges           %s", good ? "on" : "NOT FOUND");
    }

    {
        // The game writes the name of the Windows version into its log. For anything newer than 2003 it takes whatever was in
        // memory, and crashes. Now it goes on to the last name it knows.
        int n; BYTE *name = Find(im.text, im.textEnd, "83 FF 05 0F 85 ?? ?? 00 00 85 F6 75 0B 5F 5E C7 01 ?? ?? ?? ?? 5B 59 C3 83 FE 01 75 0B 5F 5E C7 01 ?? ?? ?? ?? 5B 59 C3 5F 5E C7 01", &n);
        if (name && n == 1) Code(name + 5).Raw({0x1F, 0, 0, 0}).Put();
        log("  start on new Windows   %s", name && n == 1 ? "on" : "NOT FOUND");
    }

    if (!opt.steamFile) log("  play over Steam        off in the settings");
    else
    {
        auto find = [&](const char *p) { int n; BYTE *at = Find(im.text, im.textEnd, p, &n); return n == 1 ? at : 0; };
        BYTE *bind = find("6A 10 57 50 FF 15 ?? ?? ?? ?? 83 F8 FF 75 21 FF 15"), *name = find("8D 45 0C 50 57 FF 36 C7 45 0C 10 00 00 00 FF 15");
        BYTE *send = find("66 C7 45 F0 02 00 FF 75 08 89 7E 1C FF 36 FF 15"), *empty = find("6A 00 6A 00 6A 00 68 00 04 00 00 8D 44 24 14 50 FF 36 FF 15");
        BYTE *receive = find("FF 75 0C FF 75 08 FF 36 FF 15 ?? ?? ?? ?? 8B F8 83 FF FF 75 1A");
        BYTE *address = find("55 8B EC 8B 45 08 53 56 8B F1 8B 4E 50 57 8D 7E 48 89 07 E8");
        DWORD *slot = 0; int slots = 0;
        if (address) for (DWORD *d = (DWORD *)im.rdata; (BYTE *)(d + 1) <= im.rdataEnd; d++) if (*d == (DWORD)address) { slot = d; slots++; }
        bool good = bind && name && send && empty && receive && slots == 1;
        if (good) for (BYTE *b : {bind, name, send, receive}) good = good && b > empty && b - empty < 0x400;     // all in the same class
        good = good && U32(empty + 20) == U32(receive + 10);                    // both call the same function of Windows
        if (good)
        {
            g_steam.file = opt.steamFile; g_steam.log = log;
            g_setLanAddress = (bool(__fastcall *)(void *, int, DWORD))address;
            Code(bind + 4).Rel(0xE8, OnBind).Pad(6).Put(); Code(name + 14).Rel(0xE8, OnSocketName).Pad(6).Put();
            Code(send + 14).Rel(0xE8, OnSendTo).Pad(6).Put(); Code(empty + 18).Rel(0xE8, OnEmptySocket).Pad(6).Put();
            Code(receive + 8).Rel(0xE8, OnReceiveFrom).Pad(6).Put();
            DWORD to = (DWORD)OnSetLanAddress; Write(slot, &to, 4);
        }
        log("  play over Steam        %s", good ? "on" : "NOT FOUND");

        // the two buttons, by the names the menu film calls them with: push name / lea ecx / mov esi, function
        auto button = [&](const char *name) -> BYTE *
        {
            size_t len = strlen(name) + 1; BYTE *at = 0; int hits = 0;
            for (BYTE *s = im.rdata; s + len <= im.rdataEnd; s++) if (*s == (BYTE)*name && !memcmp(s, name, len)) { at = s; hits++; }
            if (hits != 1) return 0;
            BYTE *use = 0; hits = 0;
            for (BYTE *p = im.text; p + 16 <= im.textEnd; p++) if (*p == 0x68 && U32(p + 1) == (DWORD)at && !memcmp(p + 5, "\x8D\x4D\x08\xBE", 4)) { use = p + 9; hits++; }
            return hits == 1 ? use : 0;
        };
        BYTE *lan = button("AptMainMenu::LAN"), *online = button("AptMainMenu::OnlineButtonPressed");
        BYTE *label = find("FF 52 38 50 8D 4D EC C6 45 FC 06 E8 ?? ?? ?? ?? 8D 4D E0 C6 45 FC 05 E8");
        BYTE *line = find("BE ?? ?? ?? ?? 56 8D 4D F0 E8 ?? ?? ?? ?? FF 75 10 8D 4D F0 E8 ?? ?? ?? ?? 56 8D 4D F0 E8 ?? ?? ?? ?? FF 35 ?? ?? ?? ?? EB");
        BYTE *add = find("50 57 E8 ?? ?? ?? ?? 83 4D FC FF 83 C4 0C 8D 4D F0 E8"), *lobby = find("8B 0D ?? ?? ?? ?? 8B 01 57 FF 90 D4 00 00 00 84 C0 75 07");
        // both functions begin alike: the opening calls are the same, only the menu they go to differs
        bool menu = good && lan && online && label && line && U32(lan) != U32(online) && (BYTE *)U32(lan) > im.text && (BYTE *)U32(lan) + 64 < im.textEnd
            && (BYTE *)U32(online) > im.text && (BYTE *)U32(online) + 64 < im.textEnd && !memcmp((BYTE *)U32(lan) + 10, (BYTE *)U32(online) + 10, 8);
        if (menu)
        {
            g_copyText = (void(__fastcall *)(Text *, int, const Text *))CallTarget(label + 11);
            g_setText = (void(__fastcall *)(Text *, int, const wchar_t *))CallTarget(line + 9);
            g_openLan = (void(__fastcall *)(void *, int, void *))U32(lan);
            g_viaSteam = false; g_steamButton = true;
            DWORD steam = (DWORD)OnSteamButton, network = (DWORD)OnNetworkButton;
            Write(lan, &network, 4); Write(online, &steam, 4);
            Code(label + 11).Rel(0xE8, OnLabelEntry).Put();
        }
        log("  STEAM in the main menu %s", menu ? "on" : "NOT FOUND");
        bool lines = good && line && add && lobby;
        if (lines)
        {
            g_setText = (void(__fastcall *)(Text *, int, const wchar_t *))CallTarget(line + 9); g_lineColour = (DWORD *)U32(line + 36);
            g_addLine = (void(__cdecl *)(int, const Text *, DWORD))CallTarget(add + 2); g_freeText = (void(__fastcall *)(Text *))CallTarget(add + 17);
            g_lan = (BYTE **)U32(lobby + 2);
        }
        log("  Steam in the LAN chat  %s", lines ? "on" : "NOT FOUND");
    }

    if (!opt.skipIntro) log("  skip the intro         off in the settings");
    else
    {
        // "if the intro is wanted, play ...": the game itself can go on without it, so it always takes that way
        int n1, n2;
        BYTE *ea = Find(im.text, im.textEnd, "8B 0D ?? ?? ?? ?? 38 81 F2 0A 00 00 74 26 6A 08 50 51", &n1);
        BYTE *logos = Find(im.text, im.textEnd, "A1 ?? ?? ?? ?? 38 98 F2 0A 00 00 0F 84 B7 00 00 00 8D 4D E0", &n2);
        bool good = ea && logos && n1 == 1 && n2 == 1;
        if (good) { Code(ea + 12).Raw({0xEB}).Put(); Code(logos + 11).Raw({0x90, 0xE9}).Put(); }
        log("  skip the intro         %s", good ? "on" : "NOT FOUND");
    }

    if (!opt.quickOrders) log("  quick right clicks     off in the settings");
    else
    {
        BYTE *drag = Find(im.text, im.textEnd, "8D 45 E8 50 8D 46 04 50 E8 ?? ?? ?? ?? 84 C0 74 09 6A 01 8B CE E8", &c);
        BYTE *to = drag ? CallTarget(drag + 8) : 0;
        bool good = to > im.text && to + 64 < im.textEnd && !memcmp(to, "\x8B\x54\x24\x04\x8B\x02\x56", 7);
        if (good) { g_isDrag = (bool(__fastcall *)(BYTE *, int, const POINT *, const POINT *))to; Code(drag + 8).Rel(0xE8, OnRightDrag).Put(); }
        log("  quick right clicks     %s", good ? "on" : "NOT FOUND");
    }

    if (!opt.dynamicCamera) log("  dynamic camera         off in the settings");
    else
    {
        BYTE *build = Find(im.text, im.textEnd, "8D 45 AC 50 8B CB E8 ?? ?? ?? ?? 83 BB 54 23 00 00 04 75 20 D9 05", &c);
        BYTE *tick  = Find(im.text, im.textEnd, "F3 0F 59 43 EC F3 0F 11 00 75 09 80 BB 85 23 00 00 00 74 21 8B CF E8", &c);
        BYTE *views = Find(im.text, im.textEnd, "8B 0D ?? ?? ?? ?? 8B 01 89 65 FC FF 90 B4 00 00 00 8B 0D ?? ?? ?? ?? 8B 01 8D 55 F0 52 FF 50 5C 8B D8", &c);
        BYTE *input = Find(im.text, im.textEnd, "8B 0D ?? ?? ?? ?? 38 59 15 0F 84 ?? ?? ?? ?? 38 59 16 0F 84", &c);
        BYTE *pause = Find(im.text, im.textEnd, "8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 84 C0 0F 85 F0 01 00 00 38 45 F2", &c);
        BYTE *hover = Find(im.text, im.textEnd, "A1 ?? ?? ?? ?? 05 0C 4F 00 00 3B C3 89 45 CC 74 4C 8B 0D ?? ?? ?? ?? 3B CB 74 42 8B 11 53 FF 70 04 FF 30 FF 92 34 01 00 00 EB 2C 8B 06 8B CE FF 50 18", &c);
        BYTE *under = Find(im.text, im.textEnd, "8B 06 8B CE FF 50 18 84 C0 75 27 8B CE E8 ?? ?? ?? ?? A9 00 00 01 00 75 0C 8B CE E8 ?? ?? ?? ?? F6 C4 02 74 75 8B CE E8", &c);
        auto inText = [&](BYTE *p) { return p > im.text && p + 64 < im.textEnd; };
        bool good = build && tick && views && input && pause && hover && under == hover + 43
            && U32(views + 2) == U32(input + 2)
            && inText(CallTarget(build + 6))
            && !memcmp(CallTarget(under + 13), "\x8B\x41\x08\xC3", 4) && !memcmp(CallTarget(under + 39), "\x8B\x81\x00\x02\x00\x00\xC3", 7)
            && inText(CallTarget(pause + 6)) && !memcmp(CallTarget(pause + 6), "\x8A\x81\x24\x01\x00\x00\xC3", 7);
        if (good)
        {
            g_camera = DynamicCamera();
            g_camera.strength = opt.cameraStrength; g_camera.speed = opt.cameraSpeed; g_camera.still = opt.cameraStill;
            g_ui = (BYTE **)U32(views + 2); g_view = (BYTE **)U32(views + 19); g_logic = (BYTE **)U32(pause + 2);
            g_mouse = (BYTE **)U32(hover + 1); g_windows = (BYTE **)U32(hover + 19);
            g_buildCamera = (void(__fastcall *)(BYTE *, int, float *))CallTarget(build + 6);
            Code(build + 6).Rel(0xE8, OnBuildCamera).Put();
            Code(tick + 9).Rel(0xE8, OnCameraTick).Pad(9).Put();
        }
        log("  dynamic camera         %s", good ? "on" : "NOT FOUND");
    }

    if (opt.zoomOut <= 1) log("  zooming out further    off in the settings");
    else
    {
        // mov eax,[edi] / mov ecx,edi / call [eax+4], twice: "higher than allowed? then as high as allowed"
        BYTE *high = Find(im.text, im.textEnd, "8B 07 8B CF FF 50 04 D9 46 40 DF F1 DD D8 76 0A 8B 07 8B CF FF 50 04 D9 5E 40 8B CE 88 9E DC 01 00 00", &c);
        if (high)
        {
            g_zoomOut = opt.zoomOut;
            Code(high).Rel(0xE8, OnHighest).Pad(7).Put();
            Code(high + 16).Rel(0xE8, OnHighest).Pad(7).Put();
        }
        log("  zooming out further    %s", high ? "on" : "NOT FOUND");
    }

    {
        BYTE *wheel = Find(im.text, im.textEnd, "38 9E EA 02 00 00 A1 ?? ?? ?? ?? F3 0F 2A 48 38 F3 0F 10 99 E8 01 00 00 F3 0F 5E D9", &c);
        if (wheel) Code(wheel + 11).Rel(0xE8, OnWheelStep).Put();
        log("  wheel speed            %s", wheel ? "on" : "NOT FOUND");
    }

    {
        // the particle manager's function table: +28h update, +40h and +44h draw
        BYTE *upd = Find(im.text, im.textEnd, "B8 ?? ?? ?? ?? E8 ?? ?? ?? ?? 83 EC 28 0F 57 C0 53 57 8B F9 F3 0F 11 47 60 A1", &c);
        BYTE *dr1 = Find(im.text, im.textEnd, "B8 ?? ?? ?? ?? E8 ?? ?? ?? ?? 83 EC 78 53 57 8B F9 8D 87 A8 00 00 00 33 DB 38 18", &c);
        BYTE *dr2 = Find(im.text, im.textEnd, "B8 ?? ?? ?? ?? E8 ?? ?? ?? ?? 83 EC 34 8B 45 08 53 56 8B F1 33 DB 57 89 5E 5C 8B 38", &c);
        // and the loops must use the lists where we do
        bool good = upd && dr1 && dr2 && Find(upd, upd + 0x100, "8B 47 4C 56 8B 30 3B F0 74 4E 8D 46 08 50", &c) && Find(upd, upd + 0x100, "39 99 98 00 00 00 75", &c)
            && Find(dr1, dr1 + 0x200, "8B 8E A4 00 00 00 8B 01 FF 50 20 8B F8", &c);
        DWORD *slot = 0; int slots = 0;
        if (good) for (DWORD *p = (DWORD *)im.rdata; (BYTE *)(p + 8) <= im.rdataEnd; p++)
            if (p[0] == (DWORD)upd && p[6] == (DWORD)dr1 && p[7] == (DWORD)dr2) { slot = p; slots++; }
        good = slots == 1;
        if (good)
        {
            g_particleUpdate = (void(__fastcall *)(BYTE *))upd;
            DWORD to = (DWORD)OnParticleUpdate;
            Write(slot, &to, 4);
            if (opt.smoothEffects)
            {
                g_particleDraw = (void(__fastcall *)(BYTE *, int, void *))dr1;
                g_particleDraw2 = (void(__fastcall *)(BYTE *, int, void *))dr2;
                to = (DWORD)OnParticleDraw; Write(slot + 6, &to, 4);
                to = (DWORD)OnParticleDraw2; Write(slot + 7, &to, 4);
            }
        }
        log("  smooth effects         %s", !good ? "NOT FOUND" : opt.smoothEffects ? "on" : "off in the settings");
    }

    {
        BYTE *dev = opt.sharpSlopes ? Find(im.text, im.textEnd, "38 5C 24 18 74 ?? A1 ?? ?? ?? ?? 8B 10 53 53 53 53 50 FF 52 44 83 05 ?? ?? ?? ?? 01 3B C3 7C", &c) : 0;
        g_filterDevice = dev ? (IDirect3DDevice9 **)U32(dev + 7) : 0;
        log("  slanted surfaces       %s", !opt.sharpSlopes ? "off in the settings" : dev ? "on" : "NOT FOUND");
    }

    if (opt.counter)
    {
        // mov eax,device / mov edx,[eax] / push ebx x4 / push eax / call [edx+44h]   (15 bytes, ebx = 0)
        BYTE *show = Find(im.text, im.textEnd, "38 5C 24 18 74 ?? A1 ?? ?? ?? ?? 8B 10 53 53 53 53 50 FF 52 44 83 05 ?? ?? ?? ?? 01 3B C3 7C", &c);
        if (show)
        {
            g_device = (IDirect3DDevice9 **)U32(show + 7);
            g_counter = FpsCounter();
            Code(show + 6).Rel(0xE8, OnPresent).Pad(15).Put();
        }
        log("  fps counter            %s", show ? "on" : "NOT FOUND");
    }
    else log("  fps counter            off in the settings");

    {
        // mov eax,[esi+0Ch] / test eax,eax / jne / mov ecx,esi / call create
        BYTE *make = Find(im.text, im.textEnd, "8B 46 0C 85 C0 75 09 8B CE E8 ?? ?? ?? ?? EB ?? 3B C3 75 ?? 80 7D ?? 00 8B CE 74", &c);
        BYTE *create = make ? CallTarget(make + 9) : 0;
        // the function must use the fields where we expect them
        bool good = create && create > im.text && create + 0x180 < im.textEnd
            && Find(create, create + 0x180, "39 46 20 89 45 FC", &c)
            && Find(create, create + 0x180, "FF 76 4C 53 FF 76 44 FF 76 2C FF 76 28 FF 76 18 FF 76 14 FF 35", &c);
        // the shared picture of trees and bushes: count in steps of 64 pixels instead of 32, so that 4096 fit in its list
        BYTE *s1 = Find(im.text, im.textEnd, "83 C0 1F C1 E8 05 8D 4D E4 89 45 E0 E8 ?? ?? ?? ?? 8B D0 83 C2 1F C1 EA 05 33 C9", &c);
        BYTE *s2 = Find(im.text, im.textEnd, "8B C6 C1 E0 06 3B 03 0F 87 ?? ?? ?? ?? 8D 0C 36", &c);
        BYTE *s3 = Find(im.text, im.textEnd, "8B 45 F0 C1 E0 05 C1 E7 05 8D 4D E4 89 3E 89 46 04", &c);
        BYTE *s4 = Find(im.text, im.textEnd, "6A 00 6A 01 6A 00 FF 73 04 C1 E6 05 56 56 8B CF E8", &c);
        BYTE *s5 = Find(im.text, im.textEnd, "B8 00 08 00 00 39 06 76 02 89 06 8B 07", &c);
        bool sheet = s1 && s2 && s3 && s4 && s5 && s1 < s2 && s2 < s3 && s3 < s4 && s4 - s1 < 0x200;

        bool ui = good && uiPack && SharpOpen(0, uiPack, log), world = good && sheet && opt.worldPack && SharpOpen(1, opt.worldPack, log);
        if (ui || world) { g_createTexture = (void(__fastcall *)(TextureLoad *))create; Code(make + 9).Rel(0xE8, OnCreateTexture).Put(); }
        if (world)
        {
            Code(s1 + 2).Raw({0x3F}).Put(); Code(s1 + 5).Raw({6}).Put(); Code(s1 + 21).Raw({0x3F}).Put(); Code(s1 + 24).Raw({6}).Put();
            Code(s2 + 4).Raw({7}).Put(); Code(s3 + 5).Raw({6}).Put(); Code(s3 + 8).Raw({6}).Put(); Code(s4 + 11).Raw({6}).Put();
            Code(s5).Rel(0xE8, OnSheetSize).Pad(11).Put();
        }
        log("  sharp UI               %s", !uiPack ? "off in the settings" : !good ? "NOT FOUND" : ui ? "on" : "no pictures");
        log("  sharp world            %s", !opt.worldPack ? "off in the settings" : !good || !sheet ? "NOT FOUND" : world ? "on" : "no pictures");
    }

    if (!opt.sharpGround) log("  sharp ground           off in the settings");
    else
    {
        BYTE *nearby = Find(im.text, im.textEnd, "6A 19 6A 20 FF 76 58 8D 45 F0 FF 76 54 FF 76 50 50 E8", &c);
        BYTE *away = Find(im.text, im.textEnd, "68 44 58 54 31 6A 10 FF 76 58 FF 76 54 FF 76 50 50 E8", &c);
        BYTE *dxt = Find(im.text, im.textEnd, "81 7D 1C 44 58 54 31 75 1A FF 75 20 8D 4D F0 57 FF 75 14 FF 75 10 FF 75 0C FF 75 EC E8", &c);
        BYTE *levels = Find(im.text, im.textEnd, "6A 03 FF 75 10 FF 75 08 FF 75 0C E8", &c);
        BYTE *fill = dxt ? CallTarget(dxt + 28) : 0, *square = 0, *d3d = 0;
        bool good = nearby && away && dxt && levels && CallTarget(nearby + 17) == CallTarget(away + 17) && CallTarget(nearby + 17) < dxt && dxt - CallTarget(nearby + 17) < 0x100
            && fill > im.text && fill + 0x200 < im.textEnd;
        if (good)
        {
            // in the fill function: push 0 / push 0 / push normals / add ecx,eax / push pixels / push y / push x / mov ecx,map / call
            BYTE *a = Find(fill, fill + 0x100, "6A 00 6A 00 FF 75 1C 03 C8 57 51 FF 75 DC 8B 4D 08 E8", &c), *b = Find(fill, fill + 0x120, "8B 4D E0 E8 ?? ?? ?? ?? 8B 08 8D 55 EC 52 33 FF 57 50 FF 51 48", &c);
            square = a ? CallTarget(a + 17) : 0; d3d = b ? CallTarget(b + 3) : 0;
            good = square > im.text && square < im.textEnd && d3d > im.text && d3d < im.textEnd;
        }
        if (good)
        {
            static bool once; if (!once) { once = true; InitializeCriticalSection(&g_groundLock); }
            g_bakeGround = (void *(__fastcall *)(BYTE *, int, void *, int, int, int, int, DWORD, int))CallTarget(nearby + 17);
            g_fillGround = (int(__fastcall *)(void *, int, BYTE *, int, int, int, int, int))fill;
            g_groundSquare = (const Pixel *(__fastcall *)(BYTE *, int, int, int, int, int, void *, int))square;
            g_d3dTexture = (IDirect3DTexture9 *(__fastcall *)(void *))d3d;
            Code(nearby + 17).Rel(0xE8, OnBakeNear).Put();
            Code(away + 17).Rel(0xE8, OnBakeFar).Put();
            Code(dxt + 28).Rel(0xE8, OnFillGround).Put();
            Code(levels + 1).Raw({5}).Put();        // two more smaller levels, for when the camera is far up
        }
        log("  sharp ground           %s", good ? "on" : "NOT FOUND");
    }

    {
        BYTE *call = Find(im.text, im.textEnd, "F3 0F 11 45 EC F3 0F 11 45 F0 F3 0F 11 45 F4 F3 0F 11 45 F8 E8 ?? ?? ?? ?? 84 C0 0F 84 B0 02 00 00", &c);
        BYTE *to = call ? CallTarget(call + 20) : 0;
        bool good = to > im.text && to + 0x100 < im.textEnd && Find(to, to + 16, "55 8B EC 51 57 8B F9 8B 87 FC 00 00 00", &c)
            && Find(to, to + 0x60, "39 9E AC 00 00 00 74", &c);
        if (good) { g_tilt = (bool(__fastcall *)(void *, int, float *))to; Code(call + 20).Rel(0xE8, OnTilt).Put(); }
        log("  lean and sway          %s", good ? "on" : "NOT FOUND");
    }

    if (!opt.smoothAnimations) log("  smooth animations      off in the settings");
    else
    {
        // get frame number / mov ebx,eax / cmp [esi+244h],ebx / je remembered ... mov [esi+244h],ebx
        BYTE *place = Find(im.text, im.textEnd, "8B 0D ?? ?? ?? ?? 8B 01 53 FF 50 7C 8B D8 39 9E 44 02 00 00 0F 84 17 01 00 00 A1 ?? ?? ?? ?? 8B 40 40 48 48", &c);
        if (place && !Find(place + 26, place + 0x140, "89 9E 44 02 00 00", &c)) place = 0;
        if (place) Code(place + 14).Rel(0xE8, OnPlaceKey).Pad(6).Put();
        BYTE *offs = Find(im.text, im.textEnd, "8B 01 FF 50 7C 39 86 04 02 00 00 74 3A 8D 86 D0 01 00 00 50 A1 ?? ?? ?? ?? D9 40 3C 51", &c);
        if (offs) Code(offs + 5).Rel(0xE8, OnOffsetKey).Pad(6).Put();
        log("  smooth unit movement   %s", place && offs ? "on" : place ? "on, without offsets" : "NOT FOUND");

        // mov ecx,[esi+104h] / mov eax,[ecx] / call [eax+54h] / test eax,eax / jne blend / the rounding routine
        BYTE *pose = Find(im.text, im.textEnd, "8B 8E 04 01 00 00 8B 01 FF 50 54 85 C0 75 29 8B 8E 08 01 00 00 8B 96 04 01 00 00 51 8B 8E F8 00 00 00 52 8D 46 18 50 E8", &c);
        if (pose) Code(pose + 8).Rel(0xE8, OnPoseKind).Put();
        log("  smooth animations      %s", pose ? "on" : "NOT FOUND");
        // push [ebx+50h] / mov ecx,ebx / call hand over / lea ecx,[ebx+1D0h]
        BYTE *hand = Find(im.text, im.textEnd, "FF 73 50 8B CB E8 ?? ?? ?? ?? 8D 8B D0 01 00 00 E8 ?? ?? ?? ?? 8B CB E8", &c);
        BYTE *to = hand ? CallTarget(hand + 5) : 0;     // it must read the animation and its frame where we do
        if (to > im.text && to + 0x80 < im.textEnd && Find(to, to + 0x60, "8B 90 10 01 00 00 85 D2", &c)
            && Find(to, to + 0x80, "D9 80 14 01 00 00 8B 31", &c)) { g_handOver = (DWORD)to; Code(hand + 5).Rel(0xE8, OnHandOver).Put(); }
        else hand = 0;
        log("  animation check        %s", hand ? "on (log only)" : "NOT FOUND");
    }

    if (!opt.sharpText) log("  sharp text             off in the settings");
    else
    {
        // (sum + half) / count, as 4 bits of alpha, into the letter's pixel
        BYTE *store = Find(im.text, im.textEnd, "8B 44 24 60 03 C7 33 D2 F7 74 24 68 8B D0 8B 44 24 50 C1 E2 0C 81 CA FF 0F 00 00 66 89 10", &c);
        // after the loop: new record / character, width / its first pixel
        BYTE *end = store ? Find(store, store + 0x140, "6A 0C E8 ?? ?? ?? ?? 8B F8 66 8B 84 24 D0 00 00 00 66 89 07 66 89 77 02 66 C7 47 04 00 00 8B 4B 20 8B 53 14 8B 44 8A FC 8B 10 8B 4B 28 8D 04 4A", &c) : 0;
        // before it: the first pixel goes to [esp+44h], the height comes from [esp+58h]
        bool good = end && Find(store - 0x260, store, "89 7C 24 44 8B FA 8B D1 C1 E9 02 33 C0 F3 AB 8B CA 8B 54 24 58", &c);
        if (good)
        {
            g_text = SharpText();
            g_allocLetter = (DWORD)CallTarget(end + 2);
            Code(store).Raw({0x8B, 0x44, 0x24, 0x50, 0x66, 0x89, 0x38}).Pad(30).Put();      // mov eax,[esp+50h] / mov [eax],di
            Code(end + 2).Rel(0xE8, OnLetterDone).Put();
        }
        log("  sharp text             %s", good ? "on" : "NOT FOUND");
    }
    return true;
}
