// The dynamic camera, the smooth effects and the wheels, with made-up game objects. No game code involved.
#include "../src/patch.cpp"
#include <stdio.h>
#include <stdlib.h>

static int bad = 0;
static void Check(const char *what, bool ok) { printf("%-66s %s\n", what, ok ? "ok" : "WRONG"); if (!ok) bad++; }
static void Quiet(const char *, ...) {}

// ---- the movement on its own ----
struct Run
{
    DynamicCamera c; float x = 0, y = 0, biggest = 0; float mx, my;
    void To(float nx, float ny, float ms, float step = 1000 / 120.0f, bool buttons = false, bool mouse = false, bool player = true)
    {
        for (float t = 0; t < ms - 0.01f; t += step) { c.Step(step, player, nx, ny, buttons, mouse, &mx, &my); x += mx; y += my; biggest = max(biggest, fabsf(mx)); }
    }
    // the hand moves the cursor there in `ms`
    void Glide(float x0, float y0, float x1, float y1, float ms, bool buttons = false)
    {
        for (float t = 0; t < ms; t += 1000 / 120.0f) To(x0 + (x1 - x0) * t / ms, y0 + (y1 - y0) * t / ms, 1000 / 120.0f, 1000 / 120.0f, buttons);
    }
};

static void TestMove()
{
    Run a; a.To(0.05f, -0.08f, 1000);
    Check("move: cursor in the middle, nothing moves", a.x == 0 && a.y == 0);

    float end[3], early[3]; int k = 0;
    for (float step : {1000 / 30.0f, 1000 / 60.0f, 1000 / 120.0f}) { Run r; r.To(1, 0, 400, step); early[k] = r.x; r.To(1, 0, 3000, step); end[k++] = r.x; }
    printf("    after 0.4 s: %.2f of the way, in the end %.3f\n", early[2], end[2]);
    Check("move: same path at 30, 60 and 120 fps", fabsf(early[0] - early[2]) < 0.03f && fabsf(early[1] - early[2]) < 0.02f && fabsf(end[0] - 1) < 0.001f && fabsf(end[2] - 1) < 0.001f);

    Run b; b.Glide(0, 0, 1, 0, 200); b.To(1, 0, 2000); float there = b.x; b.Glide(1, 0, 0, 0, 200); b.To(0, 0, 3000);
    Check("move: back to the middle, the view STAYS", fabsf(b.x - there) < 0.001f && fabsf(there - 1) < 0.01f);
    Check("move: smooth, no jumps", b.biggest < 0.04f);
    b.Glide(0, 0, 1, 0, 200); b.To(1, 0, 2000);
    Check("move: once more to the edge goes further", fabsf(b.x - 2 * there) < 0.01f);
    b.Glide(1, 0, -1, 0, 300); b.To(-1, 0, 2000);
    Check("move: to the other edge goes back by one", fabsf(b.x - there) < 0.02f);

    float still, most = 0;
    for (float at : {0.47f, 0.55f, 0.6f, 0.7f, 0.8f, 0.95f}) { Run s; s.To(at, 0, 4000); still = s.x; for (int i = 0; i < 60; i++) s.To(at + (i & 1 ? 0.02f : -0.02f), 0, 50); s.To(at, 0, 1500); most = max(most, s.x - still); }
    printf("    shaky hand for 3 s: at most %.3f further\n", most);
    Check("move: a shaky hand doesn't push it along", most < 0.07f);
    Run v; v.To(1, 0, 4000); still = v.x; for (int i = 0; i < 5; i++) { v.Glide(1, 0, 1, 0.9f, 200); v.Glide(1, 0.9f, 1, 0, 200); }
    Check("move: up and down along the side doesn't move it sideways", fabsf(v.x - still) < 0.001f);

    Run g; g.To(1, 0, 220); float before = g.x; g.To(1, 0, 80, 1000 / 120.0f, false, true);
    DynamicCamera far_; float click = (g.x - before) * far_.strength * 810 * tanf(0.435f);      // zoomed out to 180%, in the game's units
    printf("    moves %.1f more units during a click (the game calls it a drag from 5)\n", click);
    Check("move: a click stops it", click < 4); before = g.x; g.To(1, 0, 1000); Check("move: and it stays stopped", fabsf(g.x - before) < 0.01f);
    g.To(1, 0, 400, 1000 / 120.0f, false, true); float held = g.x; g.To(-1, 1, 1000, 1000 / 120.0f, false, true);
    Check("move: stands still while dragging", fabsf(g.x - held) < 0.002f && fabsf(g.y) < 0.002f);
    g.To(-1, 1, 1000);
    Check("move: and doesn't jump after the drag", fabsf(g.x - held) < 0.002f && fabsf(g.y) < 0.002f);

    // ten trips to the buttons at the bottom left and back: 0.25 s there, the last part of it over the buttons
    Run u; for (int i = 0; i < 10; i++) { u.Glide(0, 0, -0.5f, -0.45f, 150); u.Glide(-0.5f, -0.45f, -0.85f, -0.8f, 100, true); u.To(-0.85f, -0.8f, 1000, 1000 / 120.0f, true); u.Glide(-0.85f, -0.8f, -0.5f, -0.45f, 100, true); u.Glide(-0.5f, -0.45f, 0, 0, 150); u.To(0, 0, 500); }
    printf("    ten trips to the buttons: %.2f to the left, %.2f down (without the button check it would be about 9)\n", -u.x, -u.y);
    Check("move: reaching for the buttons hardly moves it", fabsf(u.x) < 1.5f && fabsf(u.y) < 1.5f);

    Run f; f.To(1, 0, 100); f.To(-1, 1, 500, 1000 / 120.0f, false, false, false); float film = f.x; f.To(-1, 1, 1000);
    Check("move: nothing in a film scene, no jump after it", f.x == film && f.y == 0);
}

// ---- the camera's place ----
// looks at (px, py) from `dist` away, turned by `yaw`, pitched down by 37.5 degrees
static void Look(float *m, float px, float py, float dist, float yaw)
{
    float p = 37.5f * 3.14159265f / 180, c = cosf(yaw), s = sinf(yaw);
    float r[3] = {c, s, 0}, f[3] = {-s * cosf(p), c * cosf(p), -sinf(p)};                       // right, view direction
    float u[3] = {r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]};
    for (int i = 0; i < 3; i++) { m[i * 4] = r[i]; m[i * 4 + 1] = u[i]; m[i * 4 + 2] = -f[i]; }
    m[3] = px - f[0] * dist; m[7] = py - f[1] * dist; m[11] = -f[2] * dist;
}

static float g_yaw; static BYTE g_v[0x2600], g_uiObj[0x100], g_logicObj[0x200];
static BYTE *g_vp = g_v, *g_uip = g_uiObj, *g_logicp = g_logicObj;
static void __fastcall FakeBuild(BYTE *v, int, float *m) { Look(m, *(float *)(v + 0x0C), *(float *)(v + 0x10), 450, g_yaw); }

// The user's complaint: it took the view along as soon as the cursor left the middle.
static void TestQuiet()
{
    Run a; for (int i = 0; i < 20; i++) { a.Glide(0, 0, 0.4f, 0.4f, 150); a.Glide(0.4f, 0.4f, -0.4f, -0.4f, 300); a.Glide(-0.4f, -0.4f, 0, 0, 150); } a.To(0, 0, 1000);
    Check("quiet: working around the middle moves nothing at all", a.x == 0 && a.y == 0);
    float way[5]; int k = 0; for (float n : {0.5f, 0.6f, 0.75f, 0.9f, 1.0f}) { Run r; r.Glide(0, 0, n, 0, 200); r.To(n, 0, 4000); way[k++] = r.x * r.c.strength; }
    printf("    part of half the screen it moves with the cursor at 50, 60, 75, 90, 100%%: %.3f %.3f %.3f %.3f %.3f\n    before: 0.101 0.142 0.203 0.244 0.250\n", way[0], way[1], way[2], way[3], way[4]);
    Check("quiet: starts gently behind that", way[0] < 0.01f && way[1] < 0.04f && way[4] > 0.14f);
    DynamicCamera c; c.still = 0; Check("quiet: the size can be set", c.Target(0.3f) > 0.2f); c.still = 0.9f; Check("quiet: also very large", c.Target(0.89f) == 0 && c.Target(1) == 1);
}

// The user's complaint: select a unit, send it off, the hand goes back to the unit, and the view went back with it.
static void TestOrder()
{
    for (int order = 0; order < 2; order++)
    {
        Run r; r.Glide(0, 0, 0.75f, 0.6f, 250); r.To(0.75f, 0.6f, 700); if (order) r.c.Order(0.75f, 0.6f); r.To(0.75f, 0.6f, 80, 1000 / 120.0f, false, true);
        float x = r.x, y = r.y; r.Glide(0.75f, 0.6f, -0.75f, -0.6f, 350); r.To(-0.75f, -0.6f, 2000);
        printf("    %s: view goes back by %.3f and %.3f\n", order ? "after an order" : "without one", x - r.x, y - r.y);
        if (order) Check("order: the view doesn't go back with the hand", fabsf(x - r.x) < 0.01f && fabsf(y - r.y) < 0.01f);
        if (!order) continue;
        r.To(-0.75f, -0.6f, 1500); Check("order: nothing catches up afterwards", fabsf(x - r.x) < 0.01f && fabsf(y - r.y) < 0.01f);
        r.Glide(-0.75f, -0.6f, 0, 0, 200); r.Glide(0, 0, -0.75f, 0, 200); r.To(-0.75f, 0, 2000); Check("order: later the cursor moves it as usual", x - r.x > 0.3f);
    }
    Run s; s.To(0, 0, 100); s.c.Order(0.7f, 0); s.Glide(0, 0, 1, 0, 200); s.To(1, 0, 2500); Check("order: further the same way still works", s.x > 0.95f);
}

static bool g_drag; static bool __fastcall GameDrag(BYTE *, int, const POINT *, const POINT *) { return g_drag; }
static char g_said[200]; static void Said(const char *f, ...) { va_list a; va_start(a, f); vsprintf(g_said, f, a); va_end(a); }
static float g_lookedAt; static DWORD __fastcall GameLook(BYTE *, int, const float *at) { g_lookedAt = at[0]; return 77; }
static void TestRightButton()
{
    g_isDrag = GameDrag; POINT a = {}, b = {100, 100}; BYTE m[4]; g_quickClicks = g_rightScrolls = 0;
    g_drag = false; g_rightSince = Now() - 1000; Check("right button: no movement, no scrolling", !OnRightDrag(m, 0, &a, &b));
    g_drag = true; g_rightSince = Now() - 50; Check("right button: a quick click never scrolls", !OnRightDrag(m, 0, &a, &b) && !OnRightDrag(m, 0, &a, &b) && g_quickClicks == 1);
    g_rightSince = Now() - 400; Check("right button: held for longer it scrolls", OnRightDrag(m, 0, &a, &b) && g_rightScrolls == 1);
    g_rightSince = 0; Check("right button: unknown, then the game decides", OnRightDrag(m, 0, &a, &b));
    g_lookAt = GameLook; LogFn was = g_log; g_log = Said; static BYTE v[0x40]; float at[3] = {300, 400, 0}; DWORD r = OnLookAt(v, 0, at); g_log = was;
    Check("jumps: the game's own jump still happens and is in the log", r == 77 && g_lookedAt == 300 && strstr(g_said, "jumps 500 away"));
}

static int g_menuCalls; static void *g_menuThis;
static void __fastcall MenuUpdate(void *me) { g_menuCalls++; g_menuThis = me; }
static void TestPowerMenu()
{
    g_spellUpdate = (DWORD)MenuUpdate; auto call = (void(__fastcall *)(void *))(void *)OnSpellMenu;
    g_menuCalls = 0; g_extraFrame = 1; double start = Now(); int frames = 0;
    for (; Now() - start < 1000; frames++) { call(&g_menuCalls); Sleep(5); }
    printf("    paused for 1 s: %d frames, filled in %d times\n", frames, g_menuCalls);
    Check("powers: filled in while the game is paused", g_menuCalls >= 12 && g_menuCalls <= 31 && g_menuThis == &g_menuCalls);
    g_extraFrame = 0; call(&bad); g_extraFrame = 1; g_menuCalls = 0; for (int i = 0; i < 3; i++) call(&bad);
    Check("powers: not on the extra frames while it runs", g_menuCalls == 0);
    g_extraFrame = 0;
}

static void TestPlace()
{
    DynamicCamera c; c.strength = 0.25f; float m[12], x, y;
    Look(m, 1000, 2000, 450, 0); c.OnGround(m, 1000, 2000, 0.87f, 1, 0, &x, &y);
    printf("    middle to edge: %.0f units, half the view is %.0f\n", x, 450 * tanf(0.435f));
    Check("place: cursor right, view goes right", x > 40 && x < 70 && fabsf(y) < 0.01f);
    c.OnGround(m, 1000, 2000, 0.87f, 0, 1, &x, &y);
    Check("place: cursor up, view goes forward", y > 30 && y < 60 && fabsf(x) < 0.01f);
    Look(m, 1000, 2000, 450, 3.14159265f / 2); c.OnGround(m, 1000, 2000, 0.87f, 0, 1, &x, &y);
    Check("place: also with a turned camera", x < -30 && fabsf(y) < 0.01f);
    Look(m, 1000, 2000, 900, 0); c.OnGround(m, 1000, 2000, 0.87f, 1, 0, &x, &y);
    Check("place: zoomed out it goes further", x > 90 && x < 120);

    g_view = &g_vp; g_ui = &g_uip; g_logic = &g_logicp; g_buildCamera = FakeBuild;
    *(float *)(g_v + 0x0C) = 1000; *(float *)(g_v + 0x10) = 2000; *(float *)(g_v + 0x6C) = 0.87f;
    float plain[12]; FakeBuild(g_v, 0, plain);
    OnBuildCamera(g_v, 0, m);
    Check("camera: the picture is exactly the game's own", !memcmp(m, plain, sizeof m) && !memcmp(g_look, plain, sizeof m));
    static BYTE other[0x2600]; *(float *)(other + 0x0C) = 50; OnBuildCamera(other, 0, m);
    Check("camera: other views are left alone", !memcmp(g_look, plain, sizeof m));
}

// ---- zooming out ----
static float __fastcall Lowest(void *) { return 120; }
static float __fastcall Highest(void *) { return 300; }
static __declspec(noinline) float AskHighest()
{
    static void *vt[2] = {(void *)Lowest, (void *)Highest}, *limits = vt, *hook = (void *)OnHighest; static float v;
    __asm {
        push edi
        lea edi, limits
        call hook
        fstp v
        pop edi
    }
    return v;
}
static void TestZoom()
{
    g_zoomOut = 1; Check("zoom: the original limit", AskHighest() == 300);
    g_zoomOut = 1.8f; Check("zoom: 180 percent", fabsf(AskHighest() - 540) < 0.01f);
}

// ---- is the cursor over the game's buttons? ----
struct Win { void **vt; BYTE gap[4]; DWORD status; BYTE gap2[0x200 - 12]; Win *parent; };
static Win *g_underCursor; static int g_askedX, g_askedY;
static Win *__fastcall Under(BYTE *, int, int x, int y, int) { g_askedX = x; g_askedY = y; return g_underCursor; }
static bool __fastcall Yes(Win *) { return true; }
static bool __fastcall No(Win *) { return false; }
static void *g_winVt[0x140 / 4], *g_plainVt[8], *g_mapVt[8]; static void **g_winMan = g_winVt; static BYTE g_mouseObj[0x5000];
static BYTE *g_winManP = (BYTE *)&g_winMan, *g_mouseP = g_mouseObj;
static Win g_screen, g_panel, g_button, g_map;

static void TestButtons()
{
    g_winVt[0x134 / 4] = (void *)Under; g_plainVt[6] = (void *)No; g_mapVt[6] = (void *)Yes; g_windows = &g_winManP; g_mouse = &g_mouseP;
    *(int *)(g_mouseObj + 0x4F0C) = 321; *(int *)(g_mouseObj + 0x4F10) = 654;
    g_screen.vt = g_panel.vt = g_button.vt = g_plainVt; g_map.vt = g_mapVt;
    g_screen.status = 0x10008; g_panel.status = 0x10008; g_panel.parent = &g_screen; g_button.status = 8; g_button.parent = &g_panel; g_map.status = 0x10008; g_map.parent = &g_screen;
    g_underCursor = 0; Check("buttons: open ground", !OverButtons() && g_askedX == 321 && g_askedY == 654);
    g_underCursor = &g_panel; Check("buttons: see-through frame is open ground", !OverButtons());
    g_underCursor = &g_button; Check("buttons: a button", OverButtons());
    g_underCursor = &g_map; Check("buttons: the minimap", OverButtons());
    g_screen.status = 8; g_underCursor = &g_panel; Check("buttons: inside something solid", OverButtons()); g_screen.status = 0x10008;
    g_underCursor = 0;
}

// ---- once per frame ----
static int SetAgain(bool dirty, bool flag)          // what the game would do: 1 = set the camera again
{
    static BYTE frame[64]; static DWORD r; frame[63 - 0x0D] = dirty; g_v[0x2385 + 0xB4] = flag;
    void *hook = (void *)OnCameraTick;
    __asm {
        pushad
        mov eax, hook
        lea ebx, g_v + 0B4h
        mov esi, 11111111h
        mov edi, 22222222h
        push ebp
        lea ebp, frame + 63
        call eax
        pop ebp
        setne al
        movzx eax, al
        cmp esi, 11111111h
        jne broken
        cmp edi, 22222222h
        je fine
    broken:
        mov eax, 99
    fine:
        mov r, eax
        popad
    }
    return (int)r;
}

static void TestTick()
{
    g_uiObj[0x15] = g_uiObj[0x16] = 1; *(int *)(g_logicObj + 0x110) = 2;
    g_camera = DynamicCamera(); g_time = Timing(); g_time.dt = 8.33; g_time.draws = 1000;
    g_v[0x241C] = 0;
    Check("frame: at rest the camera isn't set again", SetAgain(false, false) == 0);
    Check("frame: the game's own reasons still count", SetAgain(true, false) == 1 && SetAgain(false, true) == 1);
    float wasX = *(float *)(g_v + 0x0C);
    g_camera.x = 0.5f; Check("frame: on the way, the camera is set", SetAgain(false, false) == 1 && *(float *)(g_v + 0x0C) > wasX);
    wasX = *(float *)(g_v + 0x0C); g_camera.x = 0.5f; *(DWORD *)(g_v + 0x2354) = 1;
    Check("frame: hands off while the game moves the camera", SetAgain(false, false) == 0 && *(float *)(g_v + 0x0C) == wasX); *(DWORD *)(g_v + 0x2354) = 0;
    g_camera.x = 0.5f; g_logicObj[0x124] = 1;
    Check("frame: paused game, nothing moves", SetAgain(false, false) == 0 && *(float *)(g_v + 0x0C) == wasX);
    g_logicObj[0x124] = 0; g_camera = DynamicCamera();
}

// ---- effects ----
struct P { BYTE b[0xC0]; float *pos() { return (float *)(b + 0x1C); } };
struct Node { Node *next, *prev; BYTE *system; };
static P g_p[4]; static Node g_list, g_nodes[3]; static BYTE g_sys[3][0x200], g_manager[0x100];
struct Store { void **vt; P *first; }; static Store g_store[3];
static BYTE *__fastcall First(BYTE *s) { return (BYTE *)((Store *)s)->first; }
static void *g_storeVt[16];
static float g_seenX[4]; static int g_draws1, g_draws2, g_updates;
static void See() { for (int i = 0; i < 4; i++) g_seenX[i] = g_p[i].pos()[0]; }
static void __fastcall FakeDraw1(BYTE *, int, void *) { See(); g_draws1++; }
static void __fastcall FakeDraw2(BYTE *, int, void *) { See(); g_draws2++; }
static void __fastcall FakeUpdate(BYTE *) { g_updates++; }

static void TestEffects()
{
    g_particleDraw = FakeDraw1; g_particleDraw2 = FakeDraw2; g_particleUpdate = FakeUpdate; g_storeVt[8] = (void *)First;
    // system 0: two particles, system 1: interface effect, system 2: kind 6
    Node *n = &g_list; for (int i = 0; i < 3; i++) { n->next = &g_nodes[i]; n = n->next; n->system = g_sys[i]; } n->next = &g_list;
    *(Node **)(g_manager + 0x4C) = &g_list; g_manager[0xA8] = 1;
    for (int i = 0; i < 3; i++) { g_store[i].vt = g_storeVt; *(Store **)(g_sys[i] + 0xA4) = &g_store[i]; }
    g_store[0].first = &g_p[0]; *(P **)(g_p[0].b + 0x64) = &g_p[1]; g_store[1].first = &g_p[2]; g_store[2].first = &g_p[3];
    *(DWORD *)(g_sys[1] + 0x98) = 1; *(int *)(g_sys[2] + 0x0C) = 6;
    for (int i = 0; i < 4; i++) *(DWORD *)(g_p[i].b + 0x88) = i + 1;

    g_time = Timing(); float last = 0, worst = 0; bool back = true, ui = true, kind6 = true; double frac[4] = {0, 0.25, 0.5, 0.75};
    for (int phase = 1; phase <= 50; phase++)
    {
        g_time.phases = phase; for (P &p : g_p) p.pos()[0] += 10;
        for (double f : frac)
        {
            g_time.frac = f; OnParticleDraw(g_manager, 0, 0);
            float x = g_seenX[0]; if (phase > 2) worst = max(worst, fabsf(x - last - 2.5f)); last = x;
            back &= g_p[0].pos()[0] == phase * 10.0f && g_p[1].pos()[0] == phase * 10.0f;
            ui &= g_seenX[2] == phase * 10.0f; kind6 &= g_seenX[3] == phase * 10.0f;
            OnParticleDraw2(g_manager, 0, 0);
            kind6 &= g_seenX[0] == phase * 10.0f && (phase < 2 || fabsf(g_seenX[3] - ((phase - 1) * 10 + 10 * (float)f)) < 0.01f);
        }
    }
    Check("effects: every drawn frame moves a particle equally far", worst < 0.001f);
    Check("effects: the game gets its own positions back", back);
    Check("effects: interface effects are left alone", ui);
    Check("effects: each kind only in its own draw function", kind6 && g_draws1 == 200 && g_draws2 == 200);

    g_time.phases = 51; g_time.frac = 0; g_p[0].pos()[0] = 3; *(DWORD *)(g_p[0].b + 0x88) = 99;            // a new one in the same memory
    OnParticleDraw(g_manager, 0, 0);
    Check("effects: a new particle starts where it is, no streak", g_seenX[0] == 3);
    g_time.phases = 52; g_p[1].pos()[0] += 900; OnParticleDraw(g_manager, 0, 0);
    Check("effects: one that is put elsewhere doesn't fly there", g_seenX[1] == g_p[1].pos()[0]);
    g_time.phases = 60; g_p[1].pos()[0] += 50; OnParticleDraw(g_manager, 0, 0);
    Check("effects: after a break, no old positions", g_seenX[1] == g_p[1].pos()[0]);

    static P many[3000]; for (int i = 0; i < 3000; i++) { *(P **)(many[i].b + 0x64) = i < 2999 ? &many[i + 1] : 0; *(DWORD *)(many[i].b + 0x88) = 1000 + i; }
    g_store[0].first = many; bool all = true; g_blended = 0; g_blendMs = 0;
    for (int phase = 100; phase < 130; phase++)
    {
        g_time.phases = phase; for (P &p : many) p.pos()[1] += 4;
        for (double f : frac) { g_time.frac = f; unsigned b = g_blended; OnParticleDraw(g_manager, 0, 0); if (phase > 100) all &= g_blended - b == 3000; }
    }
    printf("    3000 particles, the game's maximum: %.2f ms a frame (a frame has 8.3)\n", g_blendMs / 120);
    Check("effects: the game's maximum of 3000 all at once", all && g_blendMs / 120 < 1);

    timeBeginPeriod(1);
    g_updates = 0; double t = Now(), next = t; int phases = 0;
    while (Now() - t < 600) { g_extraFrame = Now() < next; if (!g_extraFrame) { phases++; next += 33; } OnParticleUpdate(g_manager); Sleep(7); }
    Check("effects: while playing, one update per game frame", g_updates == phases);
    g_updates = 0; g_extraFrame = 1; t = Now(); while (Now() - t < 1100) { OnParticleUpdate(g_manager); Sleep(7); }
    printf("    time stopped: %d interface updates in 1.1 s (stock about 30)\n", g_updates);
    Check("effects: interface effects at about the stock speed when paused", g_updates >= 22 && g_updates <= 33);
    g_extraFrame = 0; timeEndPeriod(1);
}

static __declspec(noinline) float WheelNumber()     // what the game gets in xmm1
{
    static float v; static void *hook = (void *)OnWheelStep;
    __asm {
        sub esp, 16
        movups [esp], xmm1
        call hook
        movss v, xmm1
        movups xmm1, [esp]
        add esp, 16
    }
    return v;
}

static void TestWheels()
{
    float turn[2]; int k = 0;
    for (double dt : {33.0, 33.0 / 4})
    {
        g_phasesPerTick = (float)(6 / (dt / 33)); float sum = 0;
        for (int i = 0; i < (k ? 24 : 6); i++) sum += 1 / WheelNumber();
        turn[k++] = sum;
    }
    printf("    turn per tick: %.3f at 30 fps, %.3f at 120 fps\n", turn[0], turn[1]);
    Check("wheels: same turn per tick at 30 and 120 fps", fabsf(turn[0] - 1) < 1e-4f && fabsf(turn[1] - 1) < 1e-4f);
}

static void TestMouse()
{
    // windows nobody sees, as big as the main monitor, and as small as a message box
    int w = GetSystemMetrics(SM_CXSCREEN), h = GetSystemMetrics(SM_CYSCREEN); RECT before, now, full = {0, 0, w, h};
    HWND big = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, w, h, 0, 0, 0, 0), wide = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, -8, -8, w + 16, h + 16, 0, 0, 0, 0),
         small_ = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 100, 100, 300, 150, 0, 0, 0, 0);
    GetClipCursor(&before);
    bool tiny = HoldMouseIn(small_); GetClipCursor(&now);
    Check("mouse: a message box doesn't hold it", !tiny && EqualRect(&before, &now));
    bool set = HoldMouseIn(big); GetClipCursor(&now); bool again = HoldMouseIn(big); ClipCursor(0);
    Check("mouse: held on the game's monitor", EqualRect(&now, &full) && (set || EqualRect(&before, &full)));
    Check("mouse: asks Windows only when needed", !again);
    bool lost = HoldMouseIn(big); ClipCursor(0);
    Check("mouse: held again after Windows dropped it", lost || EqualRect(&before, &full));
    HoldMouseIn(wide); GetClipCursor(&now); ClipCursor(0);
    Check("mouse: a window larger than the monitor stays on it", EqualRect(&now, &full) != 0);
    GetClipCursor(&before);                          // another program may hold the mouse, too
    HoldMouse(); GetClipCursor(&now);
    Check("mouse: another program in front is left alone", EqualRect(&now, &before) != 0);
    DestroyWindow(big); DestroyWindow(wide); DestroyWindow(small_);
}

// ---- slanted surfaces: a made-up Direct3D device that only remembers its filters ----
static DWORD g_state[20][16];
static HRESULT __stdcall DevSet(IDirect3DDevice9 *, DWORD s, D3DSAMPLERSTATETYPE t, DWORD v) { g_state[s][t] = v; return 0; }
static bool g_pure;
static HRESULT __stdcall DevGet(IDirect3DDevice9 *, DWORD s, D3DSAMPLERSTATETYPE t, DWORD *v) { if (g_pure) return D3DERR_INVALIDCALL; *v = g_state[s][t]; return 0; }
static void *g_devVt[119], **g_dev = g_devVt; static IDirect3DDevice9 *g_devp = (IDirect3DDevice9 *)&g_dev;

static void TestSlopes()
{
    g_devVt[68] = (void *)DevGet; g_devVt[69] = (void *)DevSet; g_filterDevice = &g_devp; SharpenSlopes(); SharpenSlopes();
    auto set = [](DWORD s, D3DSAMPLERSTATETYPE t, DWORD v) { g_devp->SetSamplerState(s, t, v); };
    Check("slopes: our function is in place, once", g_devVt[69] == (void *)OnSetSampler && g_setSampler == DevSet);
    set(0, D3DSAMP_MINFILTER, 2); Check("slopes: UI and shadows keep their filter", g_state[0][D3DSAMP_MINFILTER] == 2);
    set(0, D3DSAMP_MIPFILTER, 2); Check("slopes: with smaller copies the better filter", g_state[0][D3DSAMP_MINFILTER] == 3 && g_state[0][D3DSAMP_MAXANISOTROPY] == 16 && g_state[0][D3DSAMP_MIPFILTER] == 2);
    set(0, D3DSAMP_MIPFILTER, 0); Check("slopes: and back", g_state[0][D3DSAMP_MINFILTER] == 2 && g_state[0][D3DSAMP_MIPFILTER] == 0);
    set(1, D3DSAMP_MIPFILTER, 1); set(1, D3DSAMP_MINFILTER, 2); set(1, D3DSAMP_MAXANISOTROPY, 2); Check("slopes: the other way round too", g_state[1][D3DSAMP_MINFILTER] == 3 && g_state[1][D3DSAMP_MIPFILTER] == 2 && g_state[1][D3DSAMP_MAXANISOTROPY] == 16);
    set(2, D3DSAMP_MIPFILTER, 2); set(2, D3DSAMP_MINFILTER, 1); set(2, D3DSAMP_ADDRESSU, 3); Check("slopes: pixelated on purpose stays pixelated", g_state[2][D3DSAMP_MINFILTER] == 1 && g_state[2][D3DSAMP_ADDRESSU] == 3);
    g_pure = true; set(3, D3DSAMP_MINFILTER, 2); bool a = g_state[3][D3DSAMP_MINFILTER] == 2; set(3, D3DSAMP_MIPFILTER, 2); a &= g_state[3][D3DSAMP_MINFILTER] == 3; set(3, D3DSAMP_MIPFILTER, 0); a &= g_state[3][D3DSAMP_MINFILTER] == 2;
    set(3, D3DSAMP_MIPFILTER, 1); set(3, D3DSAMP_MINFILTER, 2); Check("slopes: works on a device that doesn't tell its filters", a && g_state[3][D3DSAMP_MINFILTER] == 3);
    void *overlay = (void *)TestSlopes; g_devVt[69] = overlay; SharpenSlopes(); Check("slopes: an overlay on top of us stays there", g_devVt[69] == overlay && g_setSampler == DevSet);
    g_devVt[69] = (void *)DevSet; SharpenSlopes(); Check("slopes: put back when Direct3D takes it out", g_devVt[69] == (void *)OnSetSampler && g_setSampler == DevSet);
}

// ---- ground: a made-up map, squares and texture ----
static DWORD g_bits[11][1024 * 1024 / 8]; static int g_locks, g_unlocks; static UINT g_texSize = 1024; static bool g_wrongTexture;
static DWORD __stdcall TexLevels(void *) { return 5; }
static HRESULT __stdcall TexDesc(void *, UINT, D3DSURFACE_DESC *d) { d->Width = d->Height = g_texSize; d->Format = g_wrongTexture ? D3DFMT_A1R5G5B5 : D3DFMT_DXT1; return 0; }
static HRESULT __stdcall TexLock(void *, UINT l, D3DLOCKED_RECT *r, const RECT *, DWORD) { g_locks++; r->pBits = g_bits[l]; r->Pitch = (g_texSize >> l) * 2; return 0; }
static HRESULT __stdcall TexUnlock(void *, UINT) { g_unlocks++; return 0; }
static void *g_texVt[22], **g_tex = g_texVt; static int g_gameFill, g_askX0 = 99, g_askX1 = -99; static Pixel g_squareBits[32 * 32]; static int g_bakedPx; static DWORD g_bakedFmt;
static IDirect3DTexture9 *__fastcall TexOf(void *) { return (IDirect3DTexture9 *)&g_tex; }
static int __fastcall GameFill(void *, int, BYTE *, int, int, int, int, int) { g_gameFill++; return 7; }
static const Pixel *__fastcall GameSquare(BYTE *, int, int x, int y, int px, int normals, void *to, int pitch)
{
    g_askX0 = min(g_askX0, x); g_askX1 = max(g_askX1, x); if (x < 0 || y < 0 || px != 32 || normals || to || pitch) return 0;      // the map ends at 0
    for (Pixel &p : g_squareBits) p = 0xFF000000 | (x * 8 + 40) | (y * 8 + 40) << 8;
    return g_squareBits;
}
static void *__fastcall GameBake(BYTE *, int, void *out, int, int, int, int px, DWORD fmt, int) { g_bakedPx = px; g_bakedFmt = fmt; return out; }

static void TestGround()
{
    InitializeCriticalSection(&g_groundLock); g_texVt[13] = (void *)TexLevels; g_texVt[17] = (void *)TexDesc; g_texVt[19] = (void *)TexLock; g_texVt[20] = (void *)TexUnlock;
    g_d3dTexture = TexOf; g_fillGround = GameFill; g_groundSquare = GameSquare; g_bakeGround = GameBake;
    OnBakeNear(0, 0, 0, 0, 0, 16, 32, 25, 0); bool a = g_bakedPx == 64 && g_bakedFmt == kDxt1; OnBakeFar(0, 0, 0, 0, 0, 16, 16, kDxt1, 0); a &= g_bakedPx == 32; OnBakeNear(0, 0, 0, 0, 0, 8, 32, 25, 0);
    Check("ground: asks for twice the pixels, only for known pieces", a && g_bakedPx == 32 && g_bakedFmt == 25);
    int n = OnFillGround(0, 0, 0, 0, 0, 16, 64, 0);
    Check("ground: fills all 5 levels and hands them back", n == 1024 && g_locks == 5 && g_unlocks == 5 && !g_gameFill);
    Check("ground: looks one square beyond the piece", g_askX0 == -1 && g_askX1 == 16);
    auto colour = [](DWORD *b) { return *(WORD *)b; };      // the block's first colour: 5 blue, 6 green, 5 red
    WORD low = colour(&g_bits[0][255 * 512]), high = colour(&g_bits[0][0]);     // map corner is at the bottom left
    Check("ground: no black rim at the end of the map", abs((low & 31) * 255 / 31 - 40) < 9 && abs((low >> 5 & 63) * 255 / 63 - 40) < 6);
    Check("ground: upside down, like the game's", abs((high >> 5 & 63) * 255 / 63 - 160) < 6 && abs((high & 31) * 255 / 31 - 40) < 9);
    g_texSize = 512; n = OnFillGround(0, 0, 0, 0, 0, 16, 32, 0); Check("ground: far pieces", n == 512 && g_locks == 10 && !g_gameFill);
    OnFillGround(0, 0, 0, 0, 0, 16, 32, 1); OnFillGround(0, 0, 0, 0, 0, 8, 32, 0); g_wrongTexture = true; OnFillGround(0, 0, 0, 0, 0, 16, 32, 0);
    Check("ground: everything else goes the game's way", g_gameFill == 3 && g_locks == 10);
    DWORD big[3] = {0x800, 0x400, 0x1000}; bool s = true; for (int i = 0; i < 3; i++) { DWORD *p = &big[i]; void *hook = (void *)OnSheetSize; __asm { push esi
        mov esi, p
        call hook
        pop esi } s &= *p == (i == 1 ? 0x800u : 0x1000u); }
    Check("trees: the shared picture may be twice as large", s);
}

int main()
{
    g_log = Quiet;
    QueryPerformanceFrequency(&g_qpf); QueryPerformanceCounter(&g_qpc0);
    TestMove(); TestPlace(); TestZoom(); TestButtons(); TestTick(); TestEffects(); TestQuiet(); TestOrder(); TestRightButton(); TestPowerMenu(); TestWheels(); TestMouse(); TestSlopes(); TestGround();
    printf(bad ? "%d WRONG\n" : "all ok\n", bad);
    return bad != 0;
}
