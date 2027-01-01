// How long does Direct3D need for the shared tree picture (4096 instead of 2048)? It does this while loading a map.
#include <windows.h>
#include <d3d9.h>
#include <stdio.h>
int main()
{
    HMODULE x = LoadLibraryA("d3dx9_27.dll"); HRESULT(WINAPI *filter)(void *, void *, UINT, DWORD); *(FARPROC *)&filter = GetProcAddress(x, "D3DXFilterTexture");
    D3DPRESENT_PARAMETERS pp = {}; pp.Windowed = TRUE; pp.SwapEffect = D3DSWAPEFFECT_DISCARD; pp.BackBufferWidth = pp.BackBufferHeight = 8; pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    HWND w = CreateWindowA("STATIC", "", WS_POPUP, 0, 0, 8, 8, 0, 0, 0, 0); IDirect3DDevice9 *d;
    if (FAILED(Direct3DCreate9(D3D_SDK_VERSION)->CreateDevice(0, D3DDEVTYPE_HAL, w, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &d))) return 2;
    for (UINT n = 2048; n <= 4096; n *= 2)
    {
        IDirect3DTexture9 *t; if (FAILED(d->CreateTexture(n, n, 0, 0, D3DFMT_DXT5, D3DPOOL_MANAGED, &t, 0))) { puts("no texture"); return 2; }
        D3DLOCKED_RECT r; t->LockRect(0, &r, 0, 0); for (UINT i = 0; i < n * n / 4; i++) ((DWORD *)r.pBits)[i] = i * 2654435761u; t->UnlockRect(0);
        DWORD a = GetTickCount(); HRESULT h = filter(t, 0, 0, (DWORD)-1); printf("%u: %lu ms (%08lX)\n", n, GetTickCount() - a, h); t->Release();
    }
}
