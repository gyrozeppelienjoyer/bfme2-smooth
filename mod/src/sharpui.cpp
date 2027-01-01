// BFME2 Smooth - swaps in sharper pictures while the game loads them: the UI, and the textures of the world.
//
// When the game has read a picture file, it notes the picture's size and then makes a texture from it.
// It keeps the original size (used to place things) apart from the size of the texture. So a bigger
// picture can be handed over at that moment and everything stays where it was.
// No game file is changed, and pictures are recognised by content, so a different version is left alone.
#include "sharpui.h"
#include <stddef.h>
#include <string.h>
#include <wchar.h>

struct TextureLoad                                  // the game's object, checked by the pattern in patch.cpp
{
    BYTE pad00[0x08];
    void *texture;                                  // +08h, result
    BYTE pad0C[0x14 - 0x0C];
    BYTE *data; DWORD size;                         // +14h, +18h: the file
    BYTE pad1C[0x20 - 0x1C];
    BYTE *data2; DWORD size2;                       // +20h: second file for .jpg + .png pairs
    DWORD width, height, depth;                     // +28h: size of the texture to make
    DWORD origWidth, origHeight, origDepth;         // +34h: size of the picture in the file
    DWORD fileType;                                 // +40h: D3DXIMAGE_FILEFORMAT
    DWORD levels;                                   // +44h
    DWORD pad48;
    DWORD format;                                   // +4Ch: 0 = same as the file
};
static_assert(offsetof(TextureLoad, data) == 0x14 && offsetof(TextureLoad, data2) == 0x20 && offsetof(TextureLoad, origWidth) == 0x34 && offsetof(TextureLoad, format) == 0x4C, "layout");

void (__fastcall *g_createTexture)(TextureLoad *);

struct Entry { DWORD size, headCrc, fullCrc, offset, length, width, height, pad; };   // sorted by size, headCrc
struct Header { char magic[8]; DWORD count, pad; };

// Two packs: 0 = the UI, 1 = units, buildings, trees, effects. The world is the first to step back when memory gets
// short: the game itself and the UI need what is left.
struct Pack
{
    const char *name; DWORD keepFreeMB;
    HANDLE file; Entry *entries; DWORD count;
    volatile LONG swapped, skipped, failed, kb;
};
static Pack g_packs[2] = { { "UI", 400, INVALID_HANDLE_VALUE }, { "world", 900, INVALID_HANDLE_VALUE } };
static DWORD g_crc[8][256];

static DWORD Crc(const BYTE *p, DWORD n)            // same result as zlib's crc32
{
    DWORD c = ~0u;
    for (; n >= 8; n -= 8, p += 8)
    {
        DWORD a = *(const DWORD *)p ^ c, b = *(const DWORD *)(p + 4);
        c = g_crc[7][a & 255] ^ g_crc[6][a >> 8 & 255] ^ g_crc[5][a >> 16 & 255] ^ g_crc[4][a >> 24]
          ^ g_crc[3][b & 255] ^ g_crc[2][b >> 8 & 255] ^ g_crc[1][b >> 16 & 255] ^ g_crc[0][b >> 24];
    }
    while (n--) c = g_crc[0][(c ^ *p++) & 255] ^ c >> 8;
    return ~c;
}

static bool ReadAt(const Pack &k, DWORD offset, void *to, DWORD n)
{
    OVERLAPPED o = {}; o.Offset = offset; DWORD got = 0;    // own offset per call: the game loads on several threads
    return ReadFile(k.file, to, n, &got, &o) && got == n;
}

bool SharpOpen(int which, const wchar_t *path, LogFn log)
{
    Pack &k = g_packs[which];
    k.file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
    if (k.file == INVALID_HANDLE_VALUE) { log("  sharp %-16s no picture pack (%ls)", k.name, wcsrchr(path, L'\\') ? wcsrchr(path, L'\\') + 1 : path); return false; }
    if (!g_crc[0][1])
    {
        for (DWORD i = 0; i < 256; i++) { DWORD c = i; for (int b = 0; b < 8; b++) c = c & 1 ? c >> 1 ^ 0xEDB88320 : c >> 1; g_crc[0][i] = c; }
        for (DWORD i = 0; i < 256; i++) for (int t = 1; t < 8; t++) g_crc[t][i] = g_crc[t - 1][i] >> 8 ^ g_crc[0][g_crc[t - 1][i] & 255];
    }
    Header h; DWORD high = 0, size = GetFileSize(k.file, &high);
    bool ok = !high && ReadAt(k, 0, &h, sizeof h) && !memcmp(h.magic, "B2SMUI1", 8) && h.count && h.count < 20000;
    if (ok)
    {
        k.entries = (Entry *)HeapAlloc(GetProcessHeap(), 0, h.count * sizeof(Entry));
        ok = k.entries && ReadAt(k, sizeof h, k.entries, h.count * sizeof(Entry));
        for (DWORD i = 0; ok && i < h.count; i++)
            ok = k.entries[i].offset <= size && k.entries[i].length <= size - k.entries[i].offset && k.entries[i].width <= 8192 && k.entries[i].height <= 8192
              && (!i || k.entries[i - 1].size <= k.entries[i].size);
    }
    if (!ok) { log("  sharp %-16s the picture pack is damaged", k.name); CloseHandle(k.file); k.file = INVALID_HANDLE_VALUE; return false; }
    k.count = h.count;
    return true;
}

static const Entry *Match(const Pack &k, const BYTE *data, DWORD size)
{
    const Entry *entries = k.entries; const DWORD count = k.count;
    DWORD lo = 0, hi = count;
    while (lo < hi) { DWORD m = (lo + hi) / 2; if (entries[m].size < size) lo = m + 1; else hi = m; }
    if (lo == count || entries[lo].size != size) return 0;
    DWORD head = Crc(data, size < 2048 ? size : 2048);
    DWORD full = 0; bool have = false;
    for (; lo < count && entries[lo].size == size; lo++)
    {
        if (entries[lo].headCrc != head) continue;
        if (!have) { full = Crc(data, size); have = true; }
        if (entries[lo].fullCrc == full) return &entries[lo];
    }
    return 0;
}

static DWORD FreeMB() { MEMORYSTATUSEX m = { sizeof m }; GlobalMemoryStatusEx(&m); return (DWORD)(m.ullAvailVirtual >> 20); }

void __fastcall OnCreateTexture(TextureLoad *load)
{
    const Entry *e = 0; Pack *k = g_packs;
    if (load->data && !load->data2) for (k = g_packs; k < g_packs + 2 && !(e = k->count ? Match(*k, load->data, load->size) : 0); k++) {}
    if (!e) { g_createTexture(load); return; }
    if (FreeMB() < k->keepFreeMB) { InterlockedIncrement(&k->skipped); g_createTexture(load); return; }

    BYTE *ours = (BYTE *)VirtualAlloc(0, e->length, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    TextureLoad was = *load;
    if (ours && ReadAt(*k, e->offset, ours, e->length))
    {
        load->data = ours; load->size = e->length;
        load->width = e->width; load->height = e->height;
        load->fileType = 4;                         // .dds
        load->format = 0;
        if (k != g_packs && load->levels > 1) load->levels++;       // one more level on top of the ones it asked for
        g_createTexture(load);
        load->data = was.data; load->size = was.size;       // the game frees its own memory
        load->fileType = was.fileType;
    }
    if (ours) VirtualFree(ours, 0, MEM_RELEASE);
    if (load->texture) { InterlockedIncrement(&k->swapped); InterlockedExchangeAdd(&k->kb, e->length >> 10); return; }
    InterlockedIncrement(&k->failed);               // didn't work: make the normal one
    load->width = was.width; load->height = was.height; load->format = was.format; load->levels = was.levels;
    g_createTexture(load);
}

void SharpStats(LogFn log)
{
    static LONG last[2] = { -1, -1 };
    for (int i = 0; i < 2; i++)
    {
        Pack &k = g_packs[i]; LONG n = k.swapped + k.skipped + k.failed;
        if (!k.count || n == last[i]) continue;
        last[i] = n;
        log("  sharp %s: %ld pictures loaded (%ld MB), %ld left normal to save memory, %ld failed; free memory %lu MB", k.name, k.swapped, k.kb >> 10, k.skipped, k.failed, FreeMB());
    }
}
