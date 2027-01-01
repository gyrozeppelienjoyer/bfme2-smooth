// Loads a copy of game.dat into memory as plain data, applies our patches to it and writes the result
// to a file for inspection. The game's code is never run.
// Usage: test_patch <game.dat copy> <output file>
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include "../src/patch.h"

static void Print(const char *fmt, ...) { va_list a; va_start(a, fmt); vprintf(fmt, a); va_end(a); putchar('\n'); }

int main(int argc, char **argv)
{
    if (argc < 3) return 2;
    FILE *f = fopen(argv[1], "rb");
    if (!f) { puts("can't open the file"); return 2; }
    fseek(f, 0, SEEK_END); long size = ftell(f); rewind(f);
    BYTE *file = (BYTE *)malloc(size);
    fread(file, 1, size, f); fclose(f);
    IMAGE_NT_HEADERS32 *nt = (IMAGE_NT_HEADERS32 *)(file + ((IMAGE_DOS_HEADER *)file)->e_lfanew);
    BYTE *want = (BYTE *)nt->OptionalHeader.ImageBase;
    // The game's own address must be free, but Windows often uses it for this process. So the test starts
    // itself again, stopped, and reserves the address there first. Not executable on purpose.
    BYTE *im = want;
    if (argc < 4)
    {
        char self[MAX_PATH], cmd[2048];
        GetModuleFileNameA(0, self, MAX_PATH);
        snprintf(cmd, sizeof cmd, "\"%s\" \"%s\" \"%s\" child", self, argv[1], argv[2]);
        STARTUPINFOA si = { sizeof si }; PROCESS_INFORMATION pi; DWORD code = 2;
        if (!CreateProcessA(self, cmd, 0, 0, TRUE, CREATE_SUSPENDED, 0, 0, &si, &pi)) { puts("can't start the test"); return 2; }
        if (VirtualAllocEx(pi.hProcess, want, nt->OptionalHeader.SizeOfImage, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE) != want)
        { printf("address %p is not free (error %lu)\n", want, GetLastError()); TerminateProcess(pi.hProcess, 2); return 2; }
        ResumeThread(pi.hThread);
        WaitForSingleObject(pi.hProcess, INFINITE);
        GetExitCodeProcess(pi.hProcess, &code);
        return (int)code;
    }
    memcpy(im, file, nt->OptionalHeader.SizeOfHeaders);
    IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) memcpy(im + s[i].VirtualAddress, file + s[i].PointerToRawData, s[i].SizeOfRawData);
    BYTE *before = (BYTE *)malloc(nt->OptionalHeader.SizeOfImage);
    memcpy(before, im, nt->OptionalHeader.SizeOfImage);

    if (!LooksLikeGame(im)) { puts("not recognised as the game"); return 1; }
    Options all; all.zoomOut = 1.8f; all.steamFile = L"steam_api.dll"; all.smoothEdges = 8; all.skipIntro = true; all.hudSize = 0.7f; all.uiPack = L"BFME2SmoothUI.pak"; all.worldPack = L"BFME2SmoothWorld.pak";
    bool ok = InstallPatches(im, 60, all, Print);

    puts("changed bytes:");
    DWORD total = 0;
    for (DWORD i = 0; i < nt->OptionalHeader.SizeOfImage; i++)
    {
        if (im[i] == before[i]) continue;
        DWORD j = i; while (j < nt->OptionalHeader.SizeOfImage && (im[j] != before[j] || im[j + 1] != before[j + 1])) j++;
        printf("  %08lX  %2lu bytes\n", (DWORD)im + i, j - i); total += j - i; i = j;
    }
    printf("%lu bytes in total\n", total);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) memcpy(file + s[i].PointerToRawData, im + s[i].VirtualAddress, s[i].SizeOfRawData);
    f = fopen(argv[2], "wb"); fwrite(file, 1, size, f); fclose(f);

    // and once more with one core place damaged: nothing at all may change
    memcpy(im, before, nt->OptionalHeader.SizeOfImage);
    for (DWORD i = 0; i + 12 < nt->OptionalHeader.SizeOfImage; i++)
        if (!memcmp(im + i, "\x8A\xD8\x8B\x06\x8B\xCE\xFF\x90\x9C\x00\x00\x00", 12)) { im[i] = 0xCC; before[i] = 0xCC; break; }
    puts("\nwith one core place damaged:");
    bool refused = !InstallPatches(im, 60, Options(), [](const char *, ...) {});
    bool same = !memcmp(im, before, nt->OptionalHeader.SizeOfImage);
    printf("  refused: %s, memory unchanged: %s\n", refused ? "yes" : "NO", same ? "yes" : "NO");
    return ok && refused && same ? 0 : 1;
}
