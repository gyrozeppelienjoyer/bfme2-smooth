// Stands in for the mod in the update test: says which one it is.
#include <windows.h>
#include <stdio.h>
extern "C" __declspec(dllexport) void __cdecl StartMod(const wchar_t *dir) { printf("core %d in %ls\n", MARK, dir); fflush(stdout); }
