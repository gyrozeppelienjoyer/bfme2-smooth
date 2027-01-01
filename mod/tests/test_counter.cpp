// Draws the FPS counter with real Direct3D 9 in a hidden window and saves the picture.
// Usage: test_counter <output folder>
#include <windows.h>
#include <stdio.h>
#include "../src/counter.h"

static int g_failed;
static void Check(bool ok, const char *what) { printf("  %s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) g_failed++; }

static void Picture(IDirect3D9 *d3d, HWND wnd, int w, int h, D3DMULTISAMPLE_TYPE aa, double fps, const char *file)
{
    printf("%dx%d, anti-aliasing %d, %.0f fps\n", w, h, aa, fps);
    D3DPRESENT_PARAMETERS pp = {};
    pp.BackBufferWidth = w; pp.BackBufferHeight = h; pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD; pp.Windowed = TRUE; pp.hDeviceWindow = wnd; pp.MultiSampleType = aa;
    pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    IDirect3DDevice9 *dev = 0;
    HRESULT hr = d3d->CreateDevice(0, D3DDEVTYPE_HAL, wnd, D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE, &pp, &dev);
    if (FAILED(hr)) { printf("  no device (%08lX)\n", hr); g_failed++; return; }

    FpsCounter c;
    Check(c.Draw(dev) == D3D_OK && c.Shown() == -1, "shows nothing before the first measurement");
    for (double t = 0; t < 2000; t += 1000 / fps) c.Count(t);
    printf("       counter says %d\n", c.Shown());
    Check(abs(c.Shown() - (int)fps) <= 1, "right number");

    dev->Clear(0, 0, D3DCLEAR_TARGET, D3DCOLOR_XRGB(70, 110, 60), 1, 0);
    dev->BeginScene(); dev->EndScene();
    D3DVIEWPORT9 corner = { 0, 0, 10, 10, 0, 1 };    // the game may leave any viewport behind
    dev->SetViewport(&corner);
    hr = c.Draw(dev);
    printf("       result %08lX\n", hr);
    Check(hr == D3D_OK, "draws");

    IDirect3DSurface9 *back = 0, *plain = 0, *sys = 0;
    dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back);
    dev->CreateRenderTarget(w, h, D3DFMT_X8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &plain, 0);
    dev->CreateOffscreenPlainSurface(w, h, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &sys, 0);
    dev->StretchRect(back, 0, plain, 0, D3DTEXF_NONE);
    dev->GetRenderTargetData(plain, sys);
    D3DLOCKED_RECT l;
    if (SUCCEEDED(sys->LockRect(&l, 0, D3DLOCK_READONLY)))
    {
        int cw = w < 480 ? w : 480, ch = h < 160 ? h : 160; unsigned bright = 0;    // top right part only
        BITMAPFILEHEADER bf = { 0x4D42, (DWORD)(54 + cw * ch * 4), 0, 0, 54 };
        BITMAPINFOHEADER bi = { 40, cw, -ch, 1, 32 };
        FILE *f = fopen(file, "wb"); fwrite(&bf, 14, 1, f); fwrite(&bi, 40, 1, f);
        for (int y = 0; y < ch; y++)
        {
            DWORD *row = (DWORD *)((BYTE *)l.pBits + y * l.Pitch) + (w - cw);
            for (int x = 0; x < cw; x++) if ((row[x] & 0xFFFFFF) == 0xFFDC5A) bright++;
            fwrite(row, 4, cw, f);
        }
        fclose(f); sys->UnlockRect();
        Check(bright > 50, "the number is in the picture");
    }
    else Check(false, "read the picture back");
    back->Release(); plain->Release(); sys->Release();
    hr = dev->Reset(&pp);                           // fails if the counter kept anything (Alt+Tab would break)
    Check(hr == D3D_OK, "device can be reset afterwards");
    dev->Release();
}

int main(int argc, char **argv)
{
    char file[3][MAX_PATH];
    for (int i = 0; i < 3; i++) snprintf(file[i], MAX_PATH, "%s\\counter%d.bmp", argc > 1 ? argv[1] : ".", i + 1);
    HWND wnd = CreateWindowA("STATIC", "test", WS_POPUP, 0, 0, 64, 64, 0, 0, 0, 0);
    IDirect3D9 *d3d = Direct3DCreate9(D3D_SDK_VERSION);
    if (!d3d || !wnd) { puts("no Direct3D"); return 2; }
    Picture(d3d, wnd, 2560, 1440, D3DMULTISAMPLE_NONE, 60, file[0]);
    Picture(d3d, wnd, 2560, 1440, D3DMULTISAMPLE_4_SAMPLES, 144, file[1]);
    Picture(d3d, wnd, 800, 600, D3DMULTISAMPLE_NONE, 97, file[2]);
    d3d->Release();
    printf(g_failed ? "\n%d FAILED\n" : "\nall ok\n", g_failed);
    return g_failed != 0;
}
