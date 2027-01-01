// BFME2 Smooth - core.dll, the mod itself. The starter (loader.cpp) loads it before the game's own code runs.
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include "patch.h"
#include "version.h"

static wchar_t g_dir[MAX_PATH];
static FILE *g_file;

static void Log(const char *fmt, ...)
{
    if (!g_file) return;
    va_list a;
    va_start(a, fmt);
    _lock_file(g_file);                             // the Steam part writes from its own thread
    vfprintf(g_file, fmt, a);
    va_end(a);
    fputc('\n', g_file);
    fflush(g_file);
    _unlock_file(g_file);
}

// ---- start ----------------------------------------------------------------------------------------

// dir = the game's folder, with a backslash at the end
extern "C" __declspec(dllexport) void __cdecl StartMod(const wchar_t *dir)
{
    BYTE *game = (BYTE *)GetModuleHandleW(0);
    if (!LooksLikeGame(game)) return;               // the launcher or another tool: stay out of the way

    if (lstrlenW(dir) >= MAX_PATH) return;
    lstrcpyW(g_dir, dir);
    wchar_t ini[MAX_PATH + 32], log[MAX_PATH + 32];
    lstrcpyW(ini, g_dir); lstrcatW(ini, L"BFME2Smooth.ini");
    lstrcpyW(log, g_dir); lstrcatW(log, L"BFME2Smooth.log");
    int fps = (int)GetPrivateProfileIntW(L"smooth", L"fps", 60, ini);
    if (GetPrivateProfileIntW(L"smooth", L"log", 1, ini)) g_file = _wfopen(log, L"w");

    SYSTEMTIME t;
    GetLocalTime(&t);
    Log("BFME2 Smooth " MOD_NAME ", %04d-%02d-%02d %02d:%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute);
    lstrcpyW(log, g_dir); lstrcatW(log, L"BFME2Smooth\\update.log");
    if (FILE *u = _wfopen(log, L"r")) { char line[300] = ""; if (fgets(line, sizeof line, u)) { line[strcspn(line, "\r\n")] = 0; Log("update: %s", line); } fclose(u); }
    if (fps <= 30) { Log("fps=%d: off, the game runs as normal", fps); return; }
    if (fps > 360) fps = 360;
    wchar_t pack[MAX_PATH + 32], world[MAX_PATH + 32];
    lstrcpyW(world, g_dir); lstrcatW(world, L"BFME2SmoothWorld.pak");
    lstrcpyW(pack, g_dir); lstrcatW(pack, L"BFME2SmoothUI.pak");
    auto on = [&](const wchar_t *name) { return GetPrivateProfileIntW(L"smooth", name, 1, ini) != 0; };
    Options o;
    o.counter = on(L"counter"); o.sharpText = on(L"sharptext"); o.smoothAnimations = on(L"smoothanim");
    o.smoothEffects = on(L"smoothfx"); o.dynamicCamera = on(L"dyncam"); o.holdMouse = on(L"holdmouse"); o.quickOrders = on(L"quickorders");
    auto percent = [&](const wchar_t *name, int usual) { int v = (int)GetPrivateProfileIntW(L"smooth", name, usual, ini); return v < 0 ? 0 : v > 100 ? 100 : v; };
    o.cameraStrength = percent(L"dyncamstrength", 30) / 200.0f;
    o.cameraSpeed = 1 + percent(L"dyncamspeed", 35) / 10.0f;
    int still = percent(L"dyncamquiet", 45);
    o.cameraStill = (still > 90 ? 90 : still) / 100.0f;
    int zoom = (int)GetPrivateProfileIntW(L"smooth", L"zoomout", 180, ini);
    o.zoomOut = (zoom < 100 ? 100 : zoom > 230 ? 230 : zoom) / 100.0f;          // beyond that the far end of the view is cut off
    int size = percent(L"uisize", 70);
    o.hudSize = (size < 40 ? 40 : size) / 100.0f;
    auto part = [&](const wchar_t *name, int usual) { int v = (int)GetPrivateProfileIntW(L"smooth", name, usual, ini); return (v < 40 ? 40 : v > 130 ? 130 : v) / 100.0f; };
    o.hudBar = part(L"uisizemenu", 95); o.hudHeroes = part(L"uisizeheroes", 90);
    o.smoothEdges = (int)GetPrivateProfileIntW(L"smooth", L"smoothedges", 8, ini); o.skipIntro = on(L"skipintro");
    static wchar_t steam[MAX_PATH + 32];            // used later, when the LAN menu is opened
    lstrcpyW(steam, g_dir); lstrcatW(steam, L"steam_api.dll");
    o.steamFile = on(L"steam") && GetFileAttributesW(steam) != INVALID_FILE_ATTRIBUTES ? steam : 0;
    if (on(L"steam") && !o.steamFile) Log("steam play: there is no steam_api.dll next to the game, the LAN menu uses the real network");
    o.uiPack = on(L"sharpui") ? pack : 0; o.worldPack = on(L"sharpworld") ? world : 0;
    o.sharpGround = on(L"sharpground"); o.sharpSlopes = on(L"sharpslopes");
    MEMORYSTATUSEX m = {sizeof m};
    GlobalMemoryStatusEx(&m);
    Log("the game may use up to %.0f GB of memory", m.ullTotalVirtual / 1073741824.0);
    InstallPatches(game, fps, o, Log);
}

BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, void *)
{
    if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(self);
    return TRUE;
}
