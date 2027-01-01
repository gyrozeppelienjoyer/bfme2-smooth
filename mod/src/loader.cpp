// BFME2 Smooth - dinput8.dll that sits next to game.dat.
// The game loads it as its DirectInput library. It passes those calls on to Windows, looks for a new version of the mod, and
// loads the mod (BFME2Smooth\core.dll). It stays small and the same, because it can't replace itself while the game runs.
#include <windows.h>

// ---- the real dinput8.dll, loaded on first use --------------------------------------------------------

static FARPROC Real(const char *name)
{
    static HMODULE real;
    if (!real)
    {
        wchar_t path[MAX_PATH + 16];
        UINT n = GetSystemDirectoryW(path, MAX_PATH);
        if (!n || n >= MAX_PATH) return 0;
        lstrcatW(path, L"\\dinput8.dll");
        real = LoadLibraryW(path);
    }
    return real ? GetProcAddress(real, name) : 0;
}

extern "C" HRESULT WINAPI P_DirectInput8Create(HINSTANCE inst, DWORD version, REFIID iid, void **out, IUnknown *outer)
{
    auto f = (HRESULT(WINAPI *)(HINSTANCE, DWORD, REFIID, void **, IUnknown *))Real("DirectInput8Create");
    return f ? f(inst, version, iid, out, outer) : E_FAIL;
}
extern "C" HRESULT WINAPI P_DllCanUnloadNow() { return S_FALSE; }
extern "C" HRESULT WINAPI P_DllGetClassObject(REFCLSID clsid, REFIID iid, void **out)
{
    auto f = (HRESULT(WINAPI *)(REFCLSID, REFIID, void **))Real("DllGetClassObject");
    return f ? f(clsid, iid, out) : CLASS_E_CLASSNOTAVAILABLE;
}
extern "C" const void *WINAPI P_GetdfDIJoystick()
{
    auto f = (const void *(WINAPI *)())Real("GetdfDIJoystick");
    return f ? f() : 0;
}

// ---- start ----------------------------------------------------------------------------------------

static wchar_t g_dir[MAX_PATH + 64];                // the game's folder, with a backslash at the end
static int g_length;
static const wchar_t *In(const wchar_t *name) { lstrcpyW(g_dir + g_length, name); return g_dir; }       // valid until the next call

static void Complain(const char *what)              // only if the mod itself can't write its log
{
    HANDLE f = CreateFileW(In(L"BFME2Smooth.log"), GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
    if (f == INVALID_HANDLE_VALUE) return;
    char s[160]; DWORD n = wsprintfA(s, "BFME2 Smooth: %s (error %lu). The game runs without the mod. Run Install.cmd again.\r\n", what, GetLastError());
    WriteFile(f, s, n, &n, 0); CloseHandle(f);
}

// Another program does the work: the network can't be used from here, because Windows is still loading the game.
// We wait for it, so a new version counts right away. It gives up by itself when there is no network.
static void Refresh()
{
    wchar_t from[16];
    GetPrivateProfileStringW(L"update", L"from", L"", from, 16, In(L"BFME2Smooth.ini"));
    if (!from[0] || !GetPrivateProfileIntW(L"update", L"auto", 1, In(L"BFME2Smooth.ini"))) return;
    wchar_t program[MAX_PATH + 64], folder[MAX_PATH + 64];
    lstrcpyW(program, In(L"BFME2Smooth\\refresh.exe")); lstrcpyW(folder, In(L"BFME2Smooth"));
    STARTUPINFOW s = {sizeof s}; PROCESS_INFORMATION p;
    if (!CreateProcessW(program, 0, 0, 0, FALSE, CREATE_NO_WINDOW, 0, folder, &s, &p)) return;
    if (WaitForSingleObject(p.hProcess, 45000) == WAIT_TIMEOUT) { TerminateProcess(p.hProcess, 9); WaitForSingleObject(p.hProcess, 2000); }
    CloseHandle(p.hThread); CloseHandle(p.hProcess);
}

static void Start(HINSTANCE self)
{
    wchar_t game[MAX_PATH];
    DWORD n = GetModuleFileNameW(0, game, MAX_PATH);
    if (!n || n >= MAX_PATH) return;
    while (n && game[n - 1] != L'\\' && game[n - 1] != L'/') n--;
    if (lstrcmpiW(game + n, L"game.dat")) return;   // the launcher or another tool: stay out of the way

    n = GetModuleFileNameW(self, g_dir, MAX_PATH);
    if (!n || n >= MAX_PATH) return;
    while (n && g_dir[n - 1] != L'\\' && g_dir[n - 1] != L'/') n--;
    g_length = (int)n;

    Refresh();
    wchar_t old[MAX_PATH + 64]; lstrcpyW(old, In(L"BFME2Smooth\\core.dll.old"));
    if (GetFileAttributesW(In(L"BFME2Smooth\\core.dll")) == INVALID_FILE_ATTRIBUTES) MoveFileW(old, In(L"BFME2Smooth\\core.dll"));      // stopped halfway
    HMODULE core = LoadLibraryW(In(L"BFME2Smooth\\core.dll"));
    auto go = core ? (void(__cdecl *)(const wchar_t *))GetProcAddress(core, "StartMod") : 0;
    if (!go) { Complain("BFME2Smooth\\core.dll is missing or damaged"); return; }
    In(L""); go(g_dir);
}

BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, void *)
{
    // The game imports this DLL, so this runs before the game's own code and nothing is running yet.
    if (reason == DLL_PROCESS_ATTACH) { DisableThreadLibraryCalls(self); Start(self); }
    return TRUE;
}
