// Makes 2x sharper versions of UI pictures. Runs on this PC only, from the user's own game files.
// Usage: upscale <list.txt> <input folder> <output folder> [preview]
// List line: key ext name cells { texW texH left top right bottom }...
#include "enlarge.h"

static void WriteTga(const std::string &file, int w, int h, const BYTE *bgra, int pitch)
{
    BYTE head[18] = { 0, 0, 2 }; head[12] = (BYTE)w; head[13] = (BYTE)(w >> 8); head[14] = (BYTE)h; head[15] = (BYTE)(h >> 8); head[16] = 32; head[17] = 0x28;
    if (FILE *f = fopen(file.c_str(), "wb")) { fwrite(head, 1, 18, f); for (int y = 0; y < h; y++) fwrite(bgra + y * pitch, 4, w, f); fclose(f); }
}

// Transparent pixels still have a colour, and the graphics card mixes it into the edge next to them.
// Give them the colour of the nearest visible pixels, so edges don't get a dark or coloured rim.
static void FillTransparent(BYTE *bgra, int w, int h, int pitch)
{
    std::vector<BYTE> known((size_t)w * h);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) known[(size_t)y * w + x] = bgra[y * pitch + x * 4 + 3] >= 8;
    for (int pass = 0; pass < 6; pass++)
    {
        std::vector<BYTE> was = known;
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++)
        {
            if (was[(size_t)y * w + x]) continue;
            int s[3] = {}, n = 0;
            for (int v = std::max(0, y - 1); v <= std::min(h - 1, y + 1); v++) for (int u = std::max(0, x - 1); u <= std::min(w - 1, x + 1); u++)
                if (was[(size_t)v * w + u]) { BYTE *q = bgra + v * pitch + u * 4; for (int k = 0; k < 3; k++) s[k] += q[k]; n++; }
            if (!n) continue;
            BYTE *q = bgra + y * pitch + x * 4; for (int k = 0; k < 3; k++) q[k] = (BYTE)(s[k] / n);
            known[(size_t)y * w + x] = 1;
        }
    }
}

struct Cell { int x0, y0, x1, y1; };
struct Job { std::string key, ext, name; std::vector<Cell> cells; int tw = 0, th = 0; std::vector<Cell> raw; };

int main(int argc, char **argv)
{
    if (argc < 4) { puts("usage: upscale list.txt in out [preview]"); return 2; }
    bool png = argc > 4;
    HMODULE x = LoadLibraryA("d3dx9_27.dll");
    if (!x) { puts("d3dx9_27.dll is missing"); return 2; }
    auto info = (GetInfo)GetProcAddress(x, "D3DXGetImageInfoFromFileInMemory"); auto load = (LoadSurface)GetProcAddress(x, "D3DXLoadSurfaceFromFileInMemory");
    auto filter = (Filter)GetProcAddress(x, "D3DXFilterTexture"); auto saveT = (SaveTex)GetProcAddress(x, "D3DXSaveTextureToFileA");
    auto fromS = (LoadFromSurf)GetProcAddress(x, "D3DXLoadSurfaceFromSurface");
    D3DPRESENT_PARAMETERS pp = {}; pp.Windowed = TRUE; pp.SwapEffect = D3DSWAPEFFECT_DISCARD; pp.BackBufferWidth = pp.BackBufferHeight = 8; pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    HWND wnd = CreateWindowA("STATIC", "", WS_POPUP, 0, 0, 8, 8, 0, 0, 0, 0);
    IDirect3DDevice9 *dev = 0; IDirect3D9 *d3d = Direct3DCreate9(D3D_SDK_VERSION);
    if (FAILED(d3d->CreateDevice(0, D3DDEVTYPE_HAL, wnd, D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_MULTITHREADED | D3DCREATE_FPU_PRESERVE, &pp, &dev))) { puts("no Direct3D device"); return 2; }

    std::vector<Job> jobs;
    FILE *f = fopen(argv[1], "r"); char key[40], ext[8], name[200]; int n;
    while (f && fscanf(f, "%39s %7s %199s %d", key, ext, name, &n) == 4)
    {
        Job j; j.key = key; j.ext = ext; j.name = name;
        for (int i = 0; i < n; i++) { int q[6]; for (int &v : q) fscanf(f, "%d", &v); j.tw = q[0]; j.th = q[1]; j.raw.push_back({ q[2], q[3], q[4], q[5] }); }
        jobs.push_back(j);
    }
    if (f) fclose(f);

    std::atomic<size_t> next{ 0 }; std::atomic<int> done{ 0 }, bad{ 0 }; std::mutex gpu;
    auto work = [&] {
        for (size_t i; (i = next++) < jobs.size();)
        {
            Job &j = jobs[i];
            std::string path = std::string(argv[2]) + "\\" + j.key + "." + j.ext;
            FILE *g = fopen(path.c_str(), "rb"); if (!g) { bad++; continue; }
            fseek(g, 0, SEEK_END); std::vector<BYTE> data(ftell(g)); rewind(g); fread(data.data(), 1, data.size(), g); fclose(g);
            ImageInfo ii; Image a;
            {
                std::lock_guard<std::mutex> l(gpu); IDirect3DSurface9 *s = 0; D3DLOCKED_RECT r;
                if (FAILED(info(data.data(), (UINT)data.size(), &ii)) || ii.type != D3DRTYPE_TEXTURE || FAILED(dev->CreateOffscreenPlainSurface(ii.w, ii.h, D3DFMT_A8R8G8B8, D3DPOOL_SCRATCH, &s, 0))) { bad++; printf("skipped %s\n", j.name.c_str()); continue; }
                load(s, 0, 0, data.data(), (UINT)data.size(), 0, 1 /*no filter*/, 0, 0);
                a.w = ii.w; a.h = ii.h; a.p.resize((size_t)a.w * a.h); s->LockRect(&r, 0, D3DLOCK_READONLY);
                for (int y = 0; y < a.h; y++) { BYTE *b = (BYTE *)r.pBits + y * r.Pitch; for (int q = 0; q < a.w; q++, b += 4) { float al = b[3] / 255.f; a.at(q, y) = { { b[2] / 255.f * al, b[1] / 255.f * al, b[0] / 255.f * al, al } }; } }
                s->UnlockRect(); if (png) WriteTga(std::string(argv[3]) + "\\" + j.name + ".orig.tga", a.w, a.h, (BYTE *)r.pBits, r.Pitch);
                s->Release();
            }
            // split into cells; anything outside the known cells is done as one piece first
            for (Cell c : j.raw)
            {
                c = { c.x0 * a.w / j.tw, c.y0 * a.h / j.th, c.x1 * a.w / j.tw, c.y1 * a.h / j.th };
                c = { std::max(0, c.x0), std::max(0, c.y0), std::min(a.w, c.x1), std::min(a.h, c.y1) };
                if (c.x1 > c.x0 && c.y1 > c.y0) j.cells.push_back(c);
            }
            Image up, out; up.w = out.w = a.w * 2; up.h = out.h = a.h * 2; up.p.resize((size_t)up.w * up.h); out.p = up.p;
            UpscaleCell(a, up, 0, 0, a.w, a.h); for (Cell &c : j.cells) UpscaleCell(a, up, c.x0, c.y0, c.x1, c.y1);
            SharpenCell(up, out, 0, 0, up.w, up.h, 0.9f); for (Cell &c : j.cells) SharpenCell(up, out, c.x0 * 2, c.y0 * 2, c.x1 * 2, c.y1 * 2, 0.9f);

            std::lock_guard<std::mutex> l(gpu);
            IDirect3DTexture9 *t = 0, *dx = 0; D3DLOCKED_RECT r; bool alpha = false;
            dev->CreateTexture(out.w, out.h, 0, 0, D3DFMT_A8R8G8B8, D3DPOOL_SCRATCH, &t, 0); t->LockRect(0, &r, 0, 0);
            for (int y = 0; y < out.h; y++)
            {
                BYTE *b = (BYTE *)r.pBits + y * r.Pitch;
                for (int q = 0; q < out.w; q++, b += 4)
                {
                    Px p = out.at(q, y); float al = p.c[3]; int o[4];
                    for (int k = 0; k < 3; k++) o[k] = (int)(std::clamp(al > 1 / 512.f ? p.c[k] / al : 0.f, 0.f, 1.f) * 255 + 0.5f);
                    o[3] = (int)(al * 255 + 0.5f); if (o[3] < 255) alpha = true;
                    b[2] = (BYTE)o[0]; b[1] = (BYTE)o[1]; b[0] = (BYTE)o[2]; b[3] = (BYTE)o[3];
                }
            }
            if (alpha) FillTransparent((BYTE *)r.pBits, out.w, out.h, r.Pitch);
            t->UnlockRect(0);
            std::string to = std::string(argv[3]) + "\\" + (png ? j.name + ".tga" : j.key + ".dds");
            filter(t, 0, 0, 5 /*box*/);             // smaller copies for when the game draws a picture small
            // compressed formats need a multiple of 4; a few full-screen pictures have odd sizes
            HRESULT hr = dev->CreateTexture(out.w, out.h, 0, 0, out.w % 4 || out.h % 4 ? D3DFMT_A8R8G8B8 : alpha ? D3DFMT_DXT5 : D3DFMT_DXT1, D3DPOOL_SCRATCH, &dx, 0);
            for (UINT level = 0; SUCCEEDED(hr) && level < t->GetLevelCount(); level++)
            {
                IDirect3DSurface9 *ts = 0, *ds = 0;
                t->GetSurfaceLevel(level, &ts); dx->GetSurfaceLevel(level, &ds);
                hr = fromS(ds, 0, 0, ts, 0, 0, 1, 0);
                if (SUCCEEDED(hr) && png && !level)  // preview: show what is left after compression
                {
                    fromS(ts, 0, 0, ds, 0, 0, 1, 0); ts->LockRect(&r, 0, D3DLOCK_READONLY); WriteTga(to, out.w, out.h, (BYTE *)r.pBits, r.Pitch); ts->UnlockRect();
                }
                ts->Release(); ds->Release();
            }
            if (SUCCEEDED(hr) && !png) hr = saveT(to.c_str(), 4, dx, 0);
            if (dx) dx->Release();
            t->Release();
            if (FAILED(hr)) { bad++; printf("failed %s %08lX\n", j.name.c_str(), hr); } else done++;
        }
    };
    std::vector<std::thread> th; for (unsigned i = 0; i < std::max(1u, std::thread::hardware_concurrency()); i++) th.emplace_back(work);
    for (auto &t : th) t.join();
    printf("%d done, %d failed\n", done.load(), bad.load());
    return bad ? 1 : 0;
}
