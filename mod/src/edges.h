// BFME2 Smooth - smooth edges (anti-aliasing) for the 3D world.
//
// The game draws every pixel either fully or not at all, so edges look like stairs. Graphics cards can take several samples
// per pixel, but only in pictures made for that, and such a picture can't be read directly. The game's effects (glow, heat,
// colours) do read the picture, and share its depth buffer. So the game keeps its own pictures, and for each one as large as
// the screen we have a twin with several samples. While the world is drawn, the game draws into the twin without knowing.
// Before anybody reads a picture, and when the world is finished, the twin is averaged into it. The interface is drawn
// afterwards, straight into the game's picture, so letters and icons stay exactly as they are.
#pragma once
#include <d3d9.h>

struct Edges
{
    int wanted = 8;                     // samples per pixel: 2, 4 or 8
    void (*log)(const char *fmt, ...) = 0;
    bool active = false;                // the world is being drawn right now
    unsigned worlds = 0, copies = 0;    // for the log
    int samples = 0;                    // what we got; 0 = not tried yet

    // The world is about to be drawn into the game's picture, which has just been cleared to this colour.
    bool Begin(IDirect3DDevice9 *dev, D3DCOLOR color)
    {
        if (active || broken || !dev) return false;
        IDirect3DSurface9 *back = 0, *rt = 0, *ds = 0;
        bool good = SUCCEEDED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back)) && SUCCEEDED(dev->GetRenderTarget(0, &rt))
            && SUCCEEDED(dev->GetDepthStencilSurface(&ds)) && back == rt && ds && Ready(dev, rt, ds);
        if (good)
        {
            View v(dev);
            target = rt; depthNow = depth = ds; rt = ds = 0;                    // keeps the references
            active = true;
            good = Bind(dev, false);
            if (good) dev->Clear(0, 0, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | (stencil ? D3DCLEAR_STENCIL : 0), color, 1, 0);
            else Stop(dev);
            v.Restore(dev);
            worlds += good;
        }
        Drop(back); Drop(rt); Drop(ds);
        return good;
    }

    // The world is finished: everything from here on goes into the game's own picture.
    void End(IDirect3DDevice9 *dev)
    {
        if (!active) return;
        View v(dev);
        Leave(dev);
        Stop(dev);
        v.Restore(dev);
    }

    // ---- what the game asks Direct3D for ----

    HRESULT SetTarget(IDirect3DDevice9 *dev, DWORD i, IDirect3DSurface9 *s)
    {
        if (!active || i || !s) return dev->SetRenderTarget(i, s);
        Leave(dev);
        s->AddRef(); Drop(target); target = s;
        return Bind(dev, false) ? D3D_OK : D3DERR_INVALIDCALL;
    }

    HRESULT SetDepth(IDirect3DDevice9 *dev, IDirect3DSurface9 *s)
    {
        if (!active) return dev->SetDepthStencilSurface(s);
        if (s == depthNow) return D3D_OK;
        Leave(dev);
        if (s) s->AddRef();
        Drop(depthNow); depthNow = s;
        return Bind(dev, true) ? D3D_OK : D3DERR_INVALIDCALL;
    }

    HRESULT GetTarget(IDirect3DDevice9 *dev, DWORD i, IDirect3DSurface9 **out)
    {
        if (!active || i || !out) return dev->GetRenderTarget(i, out);
        *out = target; target->AddRef();
        return D3D_OK;
    }

    HRESULT GetDepth(IDirect3DDevice9 *dev, IDirect3DSurface9 **out)
    {
        if (!active || !out) return dev->GetDepthStencilSurface(out);
        *out = depthNow;
        if (!depthNow) return D3DERR_NOTFOUND;
        depthNow->AddRef();
        return D3D_OK;
    }

    HRESULT Copy(IDirect3DDevice9 *dev, IDirect3DSurface9 *from, const RECT *fr, IDirect3DSurface9 *to, const RECT *tr, D3DTEXTUREFILTERTYPE f)
    {
        if (active && bound && bound->game == from) Average(dev, *bound);
        HRESULT hr = dev->StretchRect(from, fr, to, tr, f);
        // The game writes into a picture that has a twin: the twin has to get it, too. At once, if it is in use.
        if (active) for (Twin &t : twins) if (t.ours && t.game == to) { t.old = true; if (bound == &t) Refresh(dev, t); }
        return hr;
    }

    // Direct3D can't be reset while anybody still has pictures like these.
    void Free()
    {
        for (Twin &t : twins) { Drop(t.ours); t = Twin(); }
        Drop(ourDepth); Drop(target); Drop(depthNow);
        bound = 0; depth = 0; active = false; samples = 0; width = height = 0;
    }

private:
    struct Twin { IDirect3DSurface9 *game = 0, *ours = 0; D3DFORMAT format = D3DFMT_UNKNOWN; bool old = false; unsigned used = 0; };
    struct View                         // binding a picture resets these two
    {
        D3DVIEWPORT9 v; RECT r; bool a, b;
        explicit View(IDirect3DDevice9 *dev) { a = SUCCEEDED(dev->GetViewport(&v)); b = SUCCEEDED(dev->GetScissorRect(&r)); }
        void Restore(IDirect3DDevice9 *dev) { if (a) dev->SetViewport(&v); if (b) dev->SetScissorRect(&r); }
    };

    Twin twins[6];
    Twin *bound = 0;                    // the twin that is being drawn into
    IDirect3DSurface9 *target = 0, *depthNow = 0;       // what the game thinks it is drawing into
    IDirect3DSurface9 *depth = 0, *ourDepth = 0;        // the game's depth buffer, and its twin
    UINT width = 0, height = 0; D3DFORMAT depthFormat = D3DFMT_UNKNOWN; bool stencil = false, broken = false;
    unsigned clock = 0;

    template <class T> static void Drop(T *&p) { if (p) { p->Release(); p = 0; } }
    void Say(const char *what, HRESULT hr) { if (log) log("smooth edges: %s (%08lX), switched off", what, hr); broken = true; }

    // Is there a twin of the depth buffer, and how many samples does the card offer for these formats?
    bool Ready(IDirect3DDevice9 *dev, IDirect3DSurface9 *back, IDirect3DSurface9 *ds)
    {
        D3DSURFACE_DESC b, d;
        if (FAILED(back->GetDesc(&b)) || FAILED(ds->GetDesc(&d))) return false;
        if (b.MultiSampleType != D3DMULTISAMPLE_NONE || d.MultiSampleType != D3DMULTISAMPLE_NONE) return false;     // the driver does it already
        if (ourDepth && b.Width == width && b.Height == height && d.Format == depthFormat) return true;
        Free();
        IDirect3D9 *d3d = 0; D3DDEVICE_CREATION_PARAMETERS who; D3DDISPLAYMODE mode;
        if (FAILED(dev->GetDirect3D(&d3d))) return false;
        HRESULT hr = D3DERR_NOTAVAILABLE;
        if (SUCCEEDED(dev->GetCreationParameters(&who)) && SUCCEEDED(d3d->GetAdapterDisplayMode(who.AdapterOrdinal, &mode)))
            for (int n = wanted; n >= 2 && FAILED(hr); n /= 2)
            {
                auto ok = [&](D3DFORMAT f) { return SUCCEEDED(d3d->CheckDeviceMultiSampleType(who.AdapterOrdinal, who.DeviceType, f, FALSE, (D3DMULTISAMPLE_TYPE)n, 0)); };
                if (!ok(b.Format) || !ok(d.Format)) continue;
                hr = dev->CreateDepthStencilSurface(b.Width, b.Height, d.Format, (D3DMULTISAMPLE_TYPE)n, 0, TRUE, &ourDepth, 0);
                if (SUCCEEDED(hr)) samples = n;
            }
        d3d->Release();
        if (FAILED(hr)) { Say("the graphics card doesn't offer it", hr); return false; }
        width = b.Width; height = b.Height; depthFormat = d.Format;
        stencil = d.Format == D3DFMT_D24S8 || d.Format == D3DFMT_D15S1 || d.Format == D3DFMT_D24X4S4 || d.Format == D3DFMT_D24FS8;
        if (log) log("smooth edges: %d samples per pixel, picture %ux%u", samples, width, height);
        return true;
    }

    // The twin of a picture, made when first needed. Null: this one is drawn as before.
    Twin *For(IDirect3DDevice9 *dev, IDirect3DSurface9 *s)
    {
        D3DSURFACE_DESC d;
        if (FAILED(s->GetDesc(&d)) || d.Width != width || d.Height != height || d.MultiSampleType != D3DMULTISAMPLE_NONE) return 0;
        Twin *slot = 0;
        for (Twin &t : twins) if (t.ours && t.game == s && t.format == d.Format) { t.used = ++clock; return &t; }
        for (Twin &t : twins) if (!slot || !t.ours || (slot->ours && t.used < slot->used)) slot = &t;
        if (!slot->ours || slot->format != d.Format)
        {
            Drop(slot->ours);
            HRESULT hr = dev->CreateRenderTarget(width, height, d.Format, (D3DMULTISAMPLE_TYPE)samples, 0, FALSE, &slot->ours, 0);
            if (FAILED(hr)) { slot->ours = 0; Say("no memory for another picture", hr); return 0; }
        }
        slot->game = s; slot->format = d.Format; slot->old = false; slot->used = ++clock;
        return slot;
    }

    // Binds what the game wants, or the twins of it.
    bool Bind(IDirect3DDevice9 *dev, bool keepView)
    {
        Twin *t = depthNow && depthNow == depth ? For(dev, target) : 0;
        View v(dev);
        HRESULT hr = dev->SetRenderTarget(0, t ? t->ours : target);
        if (SUCCEEDED(hr)) hr = dev->SetDepthStencilSurface(t ? ourDepth : depthNow);
        bound = SUCCEEDED(hr) ? t : 0;
        if (bound && bound->old) Refresh(dev, *bound);
        if (keepView) v.Restore(dev);
        return SUCCEEDED(hr);
    }

    void Leave(IDirect3DDevice9 *dev) { if (bound) Average(dev, *bound); bound = 0; }

    void Average(IDirect3DDevice9 *dev, Twin &t)
    {
        HRESULT hr = dev->StretchRect(t.ours, 0, t.game, 0, D3DTEXF_NONE);
        copies++;
        if (FAILED(hr) && !broken) Say("can't read the picture", hr);
    }

    void Refresh(IDirect3DDevice9 *dev, Twin &t)
    {
        HRESULT hr = dev->StretchRect(t.game, 0, t.ours, 0, D3DTEXF_NONE);
        t.old = false;
        if (FAILED(hr) && !broken) Say("can't fill the picture", hr);
    }

    void Stop(IDirect3DDevice9 *dev)    // back to the game's own pictures
    {
        active = false; bound = 0; depth = 0;
        dev->SetRenderTarget(0, target);
        dev->SetDepthStencilSurface(depthNow);
        Drop(target); Drop(depthNow);
    }
};
