// Smooth edges with real Direct3D 9 on the graphics card, in a hidden window: the same order of steps as the game.
// Usage: test_edges <output folder>
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <math.h>
#include <vector>
#include "../src/edges.h"

static int g_failed;
static void Check(const char *what, bool ok) { printf("%-70s %s\n", what, ok ? "ok" : "WRONG"); if (!ok) g_failed++; }
static char g_said[2000];
static void Say(const char *f, ...) { va_list a; va_start(a, f); size_t n = strlen(g_said); vsnprintf(g_said + n, sizeof g_said - n - 2, f, a); strcat(g_said, "\n"); va_end(a); }

static const int W = 2560, H = 1440;
static IDirect3DDevice9 *dev;
struct V { float x, y, z, w; D3DCOLOR c; };
static void Tri(float x0, float y0, float x1, float y1, float x2, float y2, float z, D3DCOLOR c)
{
    V v[3] = {{x0 - .5f, y0 - .5f, z, 1, c}, {x1 - .5f, y1 - .5f, z, 1, c}, {x2 - .5f, y2 - .5f, z, 1, c}};
    dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
    dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
    dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 1, v, sizeof *v);
}
static void Quad(float x0, float y0, float x1, float y1, float z, D3DCOLOR c) { Tri(x0, y0, x1, y0, x0, y1, z, c); Tri(x1, y0, x1, y1, x0, y1, z, c); }

struct Pic
{
    std::vector<DWORD> p; int w, h;
    explicit Pic(IDirect3DSurface9 *s)
    {
        D3DSURFACE_DESC d; s->GetDesc(&d); w = d.Width; h = d.Height; p.assign(w * h, 0x123456);
        IDirect3DSurface9 *sys = 0; D3DLOCKED_RECT l;
        if (SUCCEEDED(dev->CreateOffscreenPlainSurface(w, h, d.Format, D3DPOOL_SYSTEMMEM, &sys, 0)) && SUCCEEDED(dev->GetRenderTargetData(s, sys)) && SUCCEEDED(sys->LockRect(&l, 0, D3DLOCK_READONLY)))
        { for (int y = 0; y < h; y++) memcpy(&p[y * w], (BYTE *)l.pBits + y * l.Pitch, w * 4); sys->UnlockRect(); }
        if (sys) sys->Release();
    }
    DWORD at(int x, int y) const { return p[y * w + x] & 0xFFFFFF; }
    int Other(int x0, int y0, int x1, int y1, DWORD a, DWORD b) const { int n = 0; for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) n += at(x, y) != a && at(x, y) != b; return n; }
    void Save(const char *dir, const char *name, int x0, int y0, int cw, int ch, int zoom) const
    {
        char file[600]; sprintf(file, "%s/%s", dir, name); FILE *f = fopen(file, "wb"); if (!f) return;
        int ow = cw * zoom, oh = ch * zoom; BITMAPFILEHEADER bf = {0x4D42, (DWORD)(54 + ow * oh * 4), 0, 0, 54}; BITMAPINFOHEADER bi = {40, ow, -oh, 1, 32};
        fwrite(&bf, 14, 1, f); fwrite(&bi, 40, 1, f);
        for (int y = 0; y < oh; y++) for (int x = 0; x < ow; x++) { DWORD c = at(x0 + x / zoom, y0 + y / zoom); fwrite(&c, 4, 1, f); }
        fclose(f);
    }
};

static const D3DCOLOR kSky = 0xFF203040, kNear = 0xFFE0C080, kHeat = 0xFF40FF40, kIcon = 0xFFFF0000;

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    IDirect3D9 *d3d = Direct3DCreate9(D3D_SDK_VERSION);
    HWND wnd = CreateWindowW(L"STATIC", L"test", WS_POPUP, 0, 0, 64, 64, 0, 0, 0, 0);
    D3DPRESENT_PARAMETERS pp = {};
    pp.BackBufferWidth = W; pp.BackBufferHeight = H; pp.BackBufferFormat = D3DFMT_A8R8G8B8; pp.BackBufferCount = 1; pp.SwapEffect = D3DSWAPEFFECT_DISCARD; pp.Windowed = TRUE;
    pp.hDeviceWindow = wnd; pp.EnableAutoDepthStencil = TRUE; pp.AutoDepthStencilFormat = D3DFMT_D24S8; pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    HRESULT hr = d3d->CreateDevice(0, D3DDEVTYPE_HAL, wnd, D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE, &pp, &dev);
    if (FAILED(hr)) { printf("no device (%08lX)\n", hr); return 1; }
    D3DADAPTER_IDENTIFIER9 id; d3d->GetAdapterIdentifier(0, 0, &id); printf("    %s\n", id.Description);

    Edges e; e.log = Say;
    for (int round = 0; round < 2; round++)         // the second time after a reset, as with Alt+Tab
    {
        printf("round %d\n", round + 1);
        IDirect3DSurface9 *back = 0, *depth = 0, *heat = 0, *low = 0; IDirect3DTexture9 *heatTex = 0, *lowTex = 0;
        dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back); dev->GetDepthStencilSurface(&depth);
        dev->CreateTexture(W, H, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &heatTex, 0); heatTex->GetSurfaceLevel(0, &heat);
        dev->CreateTexture(512, 512, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &lowTex, 0); lowTex->GetSurfaceLevel(0, &low);
        dev->SetRenderState(D3DRS_LIGHTING, 0); dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE); dev->SetRenderState(D3DRS_ZENABLE, 1); dev->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);

        // without: stairs
        dev->BeginScene();
        dev->Clear(0, 0, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, kSky, 1, 0);
        Tri(100, 100, 900, 300, 200, 900, 0.3f, kNear);
        dev->EndScene();
        Pic plain(back);
        Check("before: no pixel between the two colours", plain.Other(0, 0, W, H, kSky & 0xFFFFFF, kNear & 0xFFFFFF) == 0);

        dev->BeginScene();
        dev->Clear(0, 0, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, kSky, 1, 0);
        D3DVIEWPORT9 view = {10, 20, 2000, 1300, 0, 1}, v; dev->SetViewport(&view);
        bool on = e.Begin(dev, kSky);
        Check("world: begins", on);
        dev->GetViewport(&v); Check("world: the viewport stays", !memcmp(&v, &view, sizeof v));
        IDirect3DSurface9 *s = 0; e.GetTarget(dev, 0, &s); Check("world: the game is told its own picture", s == back); if (s) s->Release();
        s = 0; e.GetDepth(dev, &s); Check("world: ... and its own depth", s == depth); if (s) s->Release();
        D3DVIEWPORT9 full = {0, 0, (DWORD)W, (DWORD)H, 0, 1}; dev->SetViewport(&full);
        Tri(100, 100, 900, 300, 200, 900, 0.3f, kNear);

        // heat: into its own picture of the same size, behind what is already there
        e.SetTarget(dev, 0, heat); e.SetDepth(dev, depth);
        dev->Clear(0, 0, D3DCLEAR_TARGET, 0xFF000000, 1, 0);
        Quad(0, 0, 1000, 1000, 0.6f, kHeat);
        // glow: a small copy of the picture in between, and drawing into the small one
        e.SetTarget(dev, 0, back); e.SetDepth(dev, depth);
        Quad(1200, 200, 1400, 400, 0.5f, kHeat);
        hr = e.Copy(dev, back, 0, low, 0, D3DTEXF_LINEAR);
        Pic l(low), h(heat);
        Check("glow: the small copy has what was drawn just before", hr == D3D_OK && l.at(1300 * 512 / W, 300 * 512 / H) == (kHeat & 0xFFFFFF) && l.at(300 * 512 / W, 300 * 512 / H) == (kNear & 0xFFFFFF));
        Check("heat: hidden behind what stands in front", h.at(300, 300) == 0 && h.at(950, 950) == (kHeat & 0xFFFFFF) && h.at(50, 50) == (kHeat & 0xFFFFFF));
        Check("heat: its edge is smooth, too", h.Other(0, 0, 1000, 1000, 0, kHeat & 0xFFFFFF) > 500);
        e.SetTarget(dev, 0, low); e.SetDepth(dev, depth);
        dev->SetRenderState(D3DRS_ZENABLE, 0); Quad(100, 100, 200, 200, 0, kIcon); dev->SetRenderState(D3DRS_ZENABLE, 1);
        dev->GetViewport(&v); Check("glow: the small picture has its own viewport", v.Width == 512 && v.Height == 512);
        e.SetTarget(dev, 0, back); e.SetDepth(dev, depth);
        Pic l2(low); Check("glow: drawing into the small picture works", l2.at(150, 150) == (kIcon & 0xFFFFFF) && l2.at(300, 300) == l.at(300, 300));
        // colours: the picture goes into the other one, and the game draws on top of it without clearing
        e.Copy(dev, back, 0, heat, 0, D3DTEXF_NONE);
        e.SetTarget(dev, 0, heat); e.SetDepth(dev, depth);
        Quad(1500, 200, 1600, 300, 0.5f, kHeat);
        e.SetTarget(dev, 0, back); e.SetDepth(dev, depth);
        Pic h2(heat); Check("colours: the copy is kept when the game draws on it", h2.at(300, 300) == (kNear & 0xFFFFFF) && h2.at(1300, 300) == (kHeat & 0xFFFFFF) && h2.at(1550, 250) == (kHeat & 0xFFFFFF));
        // the sun: reads a small piece of the picture
        IDirect3DSurface9 *piece = 0; dev->CreateRenderTarget(16, 16, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, TRUE, &piece, 0);
        RECT from = {300, 300, 316, 316}, to = {0, 0, 16, 16}; hr = e.Copy(dev, back, &from, piece, &to, D3DTEXF_NONE);
        Check("sun: a small piece can be read", hr == D3D_OK && Pic(piece).at(8, 8) == (kNear & 0xFFFFFF)); piece->Release();
        // the viewport survives changing only the depth
        dev->SetViewport(&view); e.SetDepth(dev, 0); e.SetDepth(dev, depth); dev->GetViewport(&v);
        Check("depth: changing it leaves the viewport alone", !memcmp(&v, &view, sizeof v)); dev->SetViewport(&full);
        Quad(1700, 200, 1800, 300, 0.5f, kHeat);

        dev->SetViewport(&view);
        e.End(dev);
        dev->GetViewport(&v); Check("end: the viewport stays", !memcmp(&v, &view, sizeof v)); dev->SetViewport(&full);
        IDirect3DSurface9 *rt = 0, *ds = 0; dev->GetRenderTarget(0, &rt); dev->GetDepthStencilSurface(&ds);
        Check("end: the game's own picture and depth are back", rt == back && ds == depth && !e.active); rt->Release(); ds->Release();
        // the interface
        Quad(2000, 1000, 2100, 1100, 0, kIcon); Tri(2200, 1000, 2400, 1050, 2250, 1200, 0, kIcon);
        dev->EndScene();
        Pic now(back);
        int edge = now.Other(0, 0, 1000, 1000, kSky & 0xFFFFFF, kNear & 0xFFFFFF);
        printf("    %d pixels on the edges are in between now\n", edge);
        Check("after: smooth edges", edge > 800);
        Check("after: the inside is as before", now.at(300, 300) == (kNear & 0xFFFFFF) && now.at(1300, 300) == (kHeat & 0xFFFFFF) && now.at(1750, 250) == (kHeat & 0xFFFFFF) && now.at(2500, 1400) == (kSky & 0xFFFFFF));
        Check("interface: untouched, no smoothing", now.Other(1950, 950, W, H, kSky & 0xFFFFFF, kIcon & 0xFFFFFF) == 0);
        Check("nothing went wrong", !strstr(g_said, "switched off"));
        if (!round) { plain.Save(dir, "edges_before.bmp", 480, 190, 64, 40, 12); now.Save(dir, "edges_after.bmp", 480, 190, 64, 40, 12); printf("    log: %s", g_said); }

        // how long does it take?
        IDirect3DQuery9 *q = 0; dev->CreateQuery(D3DQUERYTYPE_EVENT, &q); LARGE_INTEGER f, a, b; QueryPerformanceFrequency(&f); double ms[2];
        for (int with = 0; with < 2; with++)
        {
            auto wait = [&] { q->Issue(D3DISSUE_END); while (q->GetData(0, 0, D3DGETDATA_FLUSH) == S_FALSE) {} };
            wait(); QueryPerformanceCounter(&a);
            for (int i = 0; i < 200; i++)
            {
                dev->BeginScene(); dev->Clear(0, 0, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, kSky, 1, 0);
                if (with) e.Begin(dev, kSky);
                for (int k = 0; k < 20; k++) Quad(0, 0, (float)W, (float)H, 0.9f - k * 0.02f, kNear);        // the whole screen 20 times over
                if (with) { e.SetTarget(dev, 0, heat); e.SetDepth(dev, depth); e.SetTarget(dev, 0, back); e.SetDepth(dev, depth); e.End(dev); }
                dev->EndScene();
            }
            wait(); QueryPerformanceCounter(&b); ms[with] = (b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart / 200;
        }
        q->Release();
        printf("    screen filled 20 times: %.2f ms without, %.2f ms with (a frame at 120 FPS has 8.33)\n", ms[0], ms[1]);
        Check("speed: fits into a frame easily", ms[1] < 4);

        heat->Release(); heatTex->Release(); low->Release(); lowTex->Release(); back->Release(); depth->Release();
        hr = dev->Reset(&pp); Check("reset: refused while our pictures exist (so giving them back matters)", hr != D3D_OK);
        e.Free();
        hr = dev->Reset(&pp); Check("reset: works after giving them back", hr == D3D_OK);
    }

    {   // the driver smooths already, or the format is unusual: stay out of the way
        Edges x; x.log = Say; IDirect3DSurface9 *ms = 0, *old = 0; dev->GetRenderTarget(0, &old);
        dev->CreateRenderTarget(W, H, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_4_SAMPLES, 0, FALSE, &ms, 0); dev->SetRenderTarget(0, ms);
        Check("other picture in use: doesn't begin", !x.Begin(dev, 0) && !x.active); x.End(dev);
        dev->SetRenderTarget(0, old); ms->Release(); old->Release();
        dev->SetDepthStencilSurface(0); Check("no depth: doesn't begin", !x.Begin(dev, 0)); x.Free();
    }
    for (int n : {2, 4}) { Edges x; x.log = Say; x.wanted = n; IDirect3DSurface9 *d = 0; dev->CreateDepthStencilSurface(W, H, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, TRUE, &d, 0); dev->SetDepthStencilSurface(d); d->Release();
        bool ok = x.Begin(dev, kSky) && x.samples == n; x.End(dev); x.Free(); Check(n == 2 ? "setting: 2 samples" : "setting: 4 samples", ok); }
    dev->SetDepthStencilSurface(0);
    ULONG left = dev->Release(); Check("nothing is left behind", left == 0);
    d3d->Release();
    printf(g_failed ? "%d WRONG\n" : "all ok\n", g_failed);
    return g_failed;
}
