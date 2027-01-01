// Feeds every original UI picture to the swap code and checks the texture that comes out.
// The "game" part is a copy of what the game does with its loader object. Usage: test_sharpui <pack> <folder with originals> [world]
#include <windows.h>
#include <d3d9.h>
#include <stdio.h>
#include <stdarg.h>
#include <string>
#include <vector>
#include "../src/sharpui.h"

struct Load { DWORD f00, f04; IDirect3DTexture9 *tex; DWORD f0c, f10; BYTE *data; DWORD size, f1c; BYTE *data2; DWORD size2, w, h, d, ow, oh, od, type, levels, f48, format, f50, f54; };
struct ImageInfo { UINT w, h, depth, mips; D3DFORMAT fmt; D3DRESOURCETYPE type; int file; };
static HRESULT(WINAPI *g_info)(const void *, UINT, ImageInfo *);
static HRESULT(WINAPI *g_make)(IDirect3DDevice9 *, const void *, UINT, UINT, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, DWORD, DWORD, D3DCOLOR, void *, void *, IDirect3DTexture9 **);
static IDirect3DDevice9 *g_dev;
static int g_calls, g_breakAt = -1;
static void Print(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); putchar('\n'); }

static void __fastcall GameCreate(TextureLoad *t)
{
    Load *l = (Load *)t; g_calls++;
    if (g_calls == g_breakAt) return;               // as if the graphics card refused
    g_make(g_dev, l->data, l->size, l->w, l->h, l->levels, 0, (D3DFORMAT)l->format, D3DPOOL_MANAGED, 0xFFFFFFFF, 5, 0, 0, 0, &l->tex);
}

int main(int argc, char **argv)
{
    if (argc < 3) return 2;
    HMODULE x = LoadLibraryA("d3dx9_27.dll"); *(FARPROC *)&g_info = GetProcAddress(x, "D3DXGetImageInfoFromFileInMemory"); *(FARPROC *)&g_make = GetProcAddress(x, "D3DXCreateTextureFromFileInMemoryEx");
    D3DPRESENT_PARAMETERS pp = {}; pp.Windowed = TRUE; pp.SwapEffect = D3DSWAPEFFECT_DISCARD; pp.BackBufferWidth = pp.BackBufferHeight = 8; pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    HWND wnd = CreateWindowA("STATIC", "", WS_POPUP, 0, 0, 8, 8, 0, 0, 0, 0);
    if (FAILED(Direct3DCreate9(D3D_SDK_VERSION)->CreateDevice(0, D3DDEVTYPE_HAL, wnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &g_dev))) { puts("no device"); return 2; }
    wchar_t pack[MAX_PATH]; MultiByteToWideChar(CP_ACP, 0, argv[1], -1, pack, MAX_PATH);
    bool world = argc > 3;
    if (!SharpOpen(world, pack, Print)) return 1;
    g_createTexture = GameCreate;
    int n = 0, bad = 0; LARGE_INTEGER q, a, b; QueryPerformanceFrequency(&q); double ms = 0, worst = 0;
    WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA((std::string(argv[2]) + "\\*.*").c_str(), &fd);
    do
    {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        FILE *f = fopen((std::string(argv[2]) + "\\" + fd.cFileName).c_str(), "rb"); std::vector<BYTE> d(fd.nFileSizeLow); fread(d.data(), 1, d.size(), f); fclose(f);
        ImageInfo i; if (FAILED(g_info(d.data(), (UINT)d.size(), &i))) { bad++; continue; }
        for (int change = 0; change < 2; change++)  // second time with one byte changed: must stay normal
        {
            if (change) { if (n % 20) break; d[d.size() / 2] ^= 1; }
            Load l = {}; l.data = d.data(); l.size = (DWORD)d.size(); l.w = l.ow = i.w; l.h = l.oh = i.h; l.type = i.file; l.levels = n % 2 ? (world ? 3 : 1) : 0;
            QueryPerformanceCounter(&a); OnCreateTexture((TextureLoad *)&l); QueryPerformanceCounter(&b);
            double t = (b.QuadPart - a.QuadPart) * 1000.0 / q.QuadPart; ms += t; if (t > worst) worst = t;
            D3DSURFACE_DESC s = {}; if (l.tex) l.tex->GetLevelDesc(0, &s);
            UINT k = change ? 1 : 2; if (world && l.tex && n % 2 && l.tex->GetLevelCount() != (change ? 3u : 4u) && i.w >= 8 && i.h >= 8) { bad++; printf("FAIL %s: %lu levels\n", fd.cFileName, l.tex->GetLevelCount()); }
            bool ok = l.tex && s.Width == i.w * k && s.Height == i.h * k && l.ow == i.w && l.oh == i.h && l.data == d.data() && l.size == d.size() && l.type == (DWORD)i.file;
            if (!ok) { bad++; printf("FAIL %s: %ux%u -> %ux%u\n", fd.cFileName, i.w, i.h, s.Width, s.Height); }
            if (!change && n == 5)                  // the sharp one is refused: the normal one must come
            {
                if (l.tex) l.tex->Release(); l.tex = 0; l.w = i.w; l.h = i.h; l.format = 0; g_breakAt = g_calls + 1;
                OnCreateTexture((TextureLoad *)&l); s = {}; if (l.tex) l.tex->GetLevelDesc(0, &s);
                printf("falls back to the normal picture: %s\n", s.Width == i.w ? "yes" : "NO"); if (s.Width != i.w) bad++;
            }
            if (l.tex) l.tex->Release();
        }
        n++;
    } while (FindNextFileA(h, &fd));
    SharpStats(Print);
    printf("%d pictures, %d wrong, %.0f ms in total, slowest %.0f ms\n", n, bad, ms, worst);
    return bad != 0;
}
