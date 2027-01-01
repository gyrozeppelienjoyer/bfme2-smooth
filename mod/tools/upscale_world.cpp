// Makes 2x sharper versions of the textures of units, buildings, trees and effects. Runs on this PC only, from the
// user's own game files. Usage: upscale_world <list.txt> <input folder> <output folder> [preview]
// List line: key ext name
//
// A .dds keeps all its levels as they are, byte for byte, and gets one sharper level on top. So from further away
// everything looks exactly as before. Colour and alpha are treated separately: here alpha isn't always transparency.
#include "enlarge.h"

static void WriteTga(const std::string &file, int w, int h, const BYTE *bgra, int pitch)
{
    BYTE head[18] = { 0, 0, 2 }; head[12] = (BYTE)w; head[13] = (BYTE)(w >> 8); head[14] = (BYTE)h; head[15] = (BYTE)(h >> 8); head[16] = 32; head[17] = 0x28;
    if (FILE *f = fopen(file.c_str(), "wb")) { fwrite(head, 1, 18, f); for (int y = 0; y < h; y++) fwrite(bgra + y * pitch, 4, w, f); fclose(f); }
}

// Does the picture continue on the other side? Compares the step across the edge with normal steps next to it.
static bool Repeats(const Image &a, bool horizontal)
{
    int n = horizontal ? a.h : a.w, last = (horizontal ? a.w : a.h) - 1; double edge = 0, normal = 0;
    for (int i = 0; i < n; i++)
    {
        auto p = [&](int k) -> const Px & { return horizontal ? a.at(k, i) : a.at(i, k); };
        for (int k = 0; k < 4; k++) { edge += fabsf(p(0).c[k] - p(last).c[k]); normal += fabsf(p(0).c[k] - p(1).c[k]) + fabsf(p(last).c[k] - p(last - 1).c[k]); }
    }
    return edge <= normal * 0.9 + n * 0.01;         // normal counts two steps
}

int main(int argc, char **argv)
{
    if (argc < 4) { puts("usage: upscale_world list.txt in out [preview]"); return 2; }
    bool preview = argc > 4;
    HMODULE x = LoadLibraryA("d3dx9_27.dll");
    if (!x) { puts("d3dx9_27.dll is missing"); return 2; }
    auto info = (GetInfo)GetProcAddress(x, "D3DXGetImageInfoFromFileInMemory"); auto load = (LoadSurface)GetProcAddress(x, "D3DXLoadSurfaceFromFileInMemory");
    auto filter = (Filter)GetProcAddress(x, "D3DXFilterTexture"); auto fromS = (LoadFromSurf)GetProcAddress(x, "D3DXLoadSurfaceFromSurface");
    D3DPRESENT_PARAMETERS pp = {}; pp.Windowed = TRUE; pp.SwapEffect = D3DSWAPEFFECT_DISCARD; pp.BackBufferWidth = pp.BackBufferHeight = 8; pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    HWND wnd = CreateWindowA("STATIC", "", WS_POPUP, 0, 0, 8, 8, 0, 0, 0, 0);
    IDirect3DDevice9 *dev = 0; IDirect3D9 *d3d = Direct3DCreate9(D3D_SDK_VERSION);
    if (FAILED(d3d->CreateDevice(0, D3DDEVTYPE_HAL, wnd, D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_MULTITHREADED | D3DCREATE_FPU_PRESERVE, &pp, &dev))) { puts("no Direct3D device"); return 2; }

    struct Job { std::string key, ext, name; };
    std::vector<Job> jobs;
    FILE *f = fopen(argv[1], "r"); char key[40], ext[8], name[200];
    while (f && fscanf(f, "%39s %7s %199s", key, ext, name) == 3) jobs.push_back({ key, ext, name });
    if (f) fclose(f);

    std::atomic<size_t> next{ 0 }; std::atomic<int> done{ 0 }, bad{ 0 }, wraps{ 0 }, raw{ 0 }; std::mutex say;
    auto fail = [&](const Job &j, const char *why) { std::lock_guard<std::mutex> l(say); bad++; printf("skipped %s: %s\n", j.name.c_str(), why); };
    auto surface = [&](int w, int h, D3DFORMAT fmt) { IDirect3DSurface9 *s = 0; dev->CreateOffscreenPlainSurface(w, h, fmt, D3DPOOL_SCRATCH, &s, 0); return s; };
    auto work = [&] {
        for (size_t i; (i = next++) < jobs.size();)
        {
            const Job &j = jobs[i];
            FILE *g = fopen((std::string(argv[2]) + "\\" + j.key + "." + j.ext).c_str(), "rb"); if (!g) { fail(j, "no file"); continue; }
            fseek(g, 0, SEEK_END); std::vector<BYTE> data(ftell(g)); rewind(g); fread(data.data(), 1, data.size(), g); fclose(g);
            ImageInfo ii; Image a; D3DLOCKED_RECT r;
            bool dds = j.ext == "dds";
            if (FAILED(info(data.data(), (UINT)data.size(), &ii)) || ii.type != D3DRTYPE_TEXTURE || (dds && ii.fmt != D3DFMT_DXT1 && ii.fmt != D3DFMT_DXT5)) { fail(j, "other format"); continue; }
            IDirect3DSurface9 *s = surface(ii.w, ii.h, D3DFMT_A8R8G8B8);
            if (!s || FAILED(load(s, 0, 0, data.data(), (UINT)data.size(), 0, 1 /*no filter*/, 0, 0))) { if (s) s->Release(); fail(j, "can't read it"); continue; }
            a.w = ii.w; a.h = ii.h; a.p.resize((size_t)a.w * a.h); bool alpha = false;
            s->LockRect(&r, 0, D3DLOCK_READONLY);
            for (int y = 0; y < a.h; y++) { BYTE *b = (BYTE *)r.pBits + y * r.Pitch; for (int q = 0; q < a.w; q++, b += 4) { a.at(q, y) = { { b[2] / 255.f, b[1] / 255.f, b[0] / 255.f, b[3] / 255.f } }; alpha |= b[3] < 255; } }
            if (preview) WriteTga(std::string(argv[3]) + "\\" + j.name + ".orig.tga", a.w, a.h, (BYTE *)r.pBits, r.Pitch);
            s->UnlockRect(); s->Release();

            bool wx = Repeats(a, true), wy = Repeats(a, false); if (wx || wy) wraps++;
            Image up, out; up.w = out.w = a.w * 2; up.h = out.h = a.h * 2; up.p.resize((size_t)up.w * up.h); out.p = up.p;
            UpscaleCell(a, up, 0, 0, a.w, a.h, wx, wy, true);
            SharpenCell(up, out, 0, 0, up.w, up.h, 0.7f, wx, wy);

            // .tga: make the smaller levels too, like the game does
            D3DFORMAT fmt = dds ? ii.fmt : alpha ? D3DFMT_DXT5 : D3DFMT_DXT1;
            IDirect3DTexture9 *t = 0; dev->CreateTexture(out.w, out.h, dds ? 1 : 0, 0, D3DFMT_A8R8G8B8, D3DPOOL_SCRATCH, &t, 0);
            if (!t) { fail(j, "no memory"); continue; }
            t->LockRect(0, &r, 0, 0);
            for (int y = 0; y < out.h; y++) { BYTE *b = (BYTE *)r.pBits + y * r.Pitch; for (int q = 0; q < out.w; q++, b += 4) { const Px &p = out.at(q, y); b[2] = (BYTE)(p.c[0] * 255 + 0.5f); b[1] = (BYTE)(p.c[1] * 255 + 0.5f); b[0] = (BYTE)(p.c[2] * 255 + 0.5f); b[3] = alpha ? (BYTE)(p.c[3] * 255 + 0.5f) : 255; } }
            t->UnlockRect(0);
            if (!dds) filter(t, 0, 0, 5 /*box*/);

            std::vector<BYTE> body; HRESULT hr = S_OK;
            for (int attempt = 0; attempt < 2; attempt++)
            {
                body.clear(); double err = 0;
                for (UINT level = 0; SUCCEEDED(hr) && level < t->GetLevelCount(); level++)
                {
                    IDirect3DSurface9 *ts = 0; t->GetSurfaceLevel(level, &ts); D3DSURFACE_DESC d; ts->GetDesc(&d);
                    bool dxt = fmt != D3DFMT_A8R8G8B8; int bw = dxt ? std::max(1u, (d.Width + 3) / 4) : d.Width, bh = dxt ? std::max(1u, (d.Height + 3) / 4) : d.Height, unit = fmt == D3DFMT_DXT1 ? 8 : dxt ? 16 : 4;
                    IDirect3DSurface9 *c = surface(dxt ? bw * 4 : d.Width, dxt ? bh * 4 : d.Height, fmt); RECT part = { 0, 0, (LONG)d.Width, (LONG)d.Height };
                    hr = !c ? E_FAIL : fromS(c, 0, dxt && (d.Width < 4 || d.Height < 4) ? 0 : &part, ts, 0, 0, dxt && (d.Width < 4 || d.Height < 4) ? 2 : 1, 0);
                    if (SUCCEEDED(hr)) { c->LockRect(&r, 0, D3DLOCK_READONLY); for (int y = 0; y < bh; y++) { BYTE *b = (BYTE *)r.pBits + y * r.Pitch; body.insert(body.end(), b, b + bw * unit); } c->UnlockRect(); }
                    if (SUCCEEDED(hr) && !level && dxt && (preview || !dds))        // what did the compression cost?
                    {
                        IDirect3DSurface9 *back = surface(d.Width, d.Height, D3DFMT_A8R8G8B8); fromS(back, 0, 0, c, 0, 0, 1, 0);
                        D3DLOCKED_RECT q; back->LockRect(&r, 0, D3DLOCK_READONLY); ts->LockRect(&q, 0, D3DLOCK_READONLY);
                        for (UINT y = 0; y < d.Height; y++) for (UINT k = 0; k < d.Width * 4; k++) { double e = ((BYTE *)r.pBits)[y * r.Pitch + k] - (double)((BYTE *)q.pBits)[y * q.Pitch + k]; err += e * e; }
                        err = sqrt(err / (d.Width * d.Height * 4.0));
                        if (preview) WriteTga(std::string(argv[3]) + "\\" + j.name + ".tga", d.Width, d.Height, (BYTE *)r.pBits, r.Pitch);
                        ts->UnlockRect(); back->UnlockRect(); back->Release();
                    }
                    if (c) c->Release(); ts->Release();
                }
                if (dds || fmt == D3DFMT_A8R8G8B8 || err < 4) break;
                fmt = D3DFMT_A8R8G8B8; raw++;       // soft glows and the like: keep them uncompressed
            }
            UINT levels = dds ? std::max(1u, ii.mips) + 1 : t->GetLevelCount();
            t->Release();
            if (FAILED(hr)) { fail(j, "can't compress it"); continue; }
            if (!preview)
            {
                DWORD h[32] = {}; bool dxt = fmt != D3DFMT_A8R8G8B8;
                h[0] = 0x20534444; h[1] = 124; h[2] = 0x21007 | (dxt ? 0x80000 : 8); h[3] = out.h; h[4] = out.w; h[5] = dxt ? out.w * out.h / (fmt == D3DFMT_DXT1 ? 2 : 1) : out.w * 4; h[7] = levels;
                h[19] = 32; if (dxt) { h[20] = 4; h[21] = fmt; } else { h[20] = 0x41; h[22] = 32; h[23] = 0xFF0000; h[24] = 0xFF00; h[25] = 0xFF; h[26] = 0xFF000000; }
                h[27] = 0x401008;
                FILE *o = fopen((std::string(argv[3]) + "\\" + j.key + ".dds").c_str(), "wb"); if (!o) { fail(j, "can't write"); continue; }
                fwrite(h, 1, 128, o); fwrite(body.data(), 1, body.size(), o); if (dds) fwrite(data.data() + 128, 1, data.size() - 128, o);
                fclose(o);
            }
            int n = ++done; if (n % 500 == 0) { std::lock_guard<std::mutex> l(say); printf("%d of %zu\n", n, jobs.size()); fflush(stdout); }
        }
    };
    std::vector<std::thread> th; for (unsigned i = 0; i < std::max(1u, std::thread::hardware_concurrency()); i++) th.emplace_back(work);
    for (auto &t : th) t.join();
    printf("%d done, %d skipped, %d repeat at the edges, %d uncompressed\n", done.load(), bad.load(), wraps.load(), raw.load());
    return 0;
}
