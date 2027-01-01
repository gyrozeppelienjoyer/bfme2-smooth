// BFME2 Smooth - refresh.exe: looks for a new version of the mod when the game starts, and puts it in place.
//
// It reads one small file from the address in BFME2Smooth.ini. That file lists the version, the files, and their SHA-256, and
// ends with a signature. Only the holder of the private key can make it; the matching public key is built in below. Without a
// valid signature, or if anything else is wrong, nothing is changed. It never goes back to an older version.
// It sends nothing about the player or the PC.
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <stdio.h>
#include <stdarg.h>
#include <string>
#include <vector>
#ifdef TEST_KEY
#include TEST_KEY
#else
#include "updatekey.h"                              // static const BYTE kKey[72]
#endif
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "bcrypt.lib")
using std::string; using std::wstring; using std::vector;

static wstring g_here;                              // our folder, with a backslash at the end
static void Say(const char *f, ...)                 // the first line is also shown in the mod's log
{
    FILE *o = _wfopen((g_here + L"update.log").c_str(), L"w");
    if (!o) return;
    va_list a; va_start(a, f); vfprintf(o, f, a); va_end(a); fputc('\n', o); fclose(o);
}

static bool Sha256(const string &data, BYTE out[32])
{
    BCRYPT_ALG_HANDLE alg; if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, 0, 0)) return false;
    BCRYPT_HASH_HANDLE h; bool good = !BCryptCreateHash(alg, &h, 0, 0, 0, 0, 0);
    if (good) { good = !BCryptHashData(h, (BYTE *)data.data(), (ULONG)data.size(), 0) && !BCryptFinishHash(h, out, 32, 0); BCryptDestroyHash(h); }
    BCryptCloseAlgorithmProvider(alg, 0); return good;
}
static bool Signed(const string &data, const BYTE signature[64])
{
    BYTE hash[32]; BCRYPT_ALG_HANDLE alg; BCRYPT_KEY_HANDLE key;
    if (!Sha256(data, hash) || BCryptOpenAlgorithmProvider(&alg, BCRYPT_ECDSA_P256_ALGORITHM, 0, 0)) return false;
    bool good = !BCryptImportKeyPair(alg, 0, BCRYPT_ECCPUBLIC_BLOB, &key, (BYTE *)kKey, sizeof kKey, 0);
    if (good) { good = !BCryptVerifySignature(key, 0, hash, 32, (BYTE *)signature, 64, 0); BCryptDestroyKey(key); }
    BCryptCloseAlgorithmProvider(alg, 0); return good;
}
static bool Hex(const string &s, BYTE *out, size_t n)
{
    if (s.size() != n * 2) return false;
    for (size_t i = 0; i < n * 2; i++)
    {
        char c = s[i]; int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (v < 0) return false;
        out[i / 2] = (BYTE)(i & 1 ? out[i / 2] | v : v << 4);
    }
    return true;
}

// One file from the network, at most "most" bytes. Only https; plain http only from this PC (for the test).
static bool Get(const wstring &url, size_t most, DWORD patience, string *out)
{
    URL_COMPONENTS u = {sizeof u}; wchar_t host[256], path[1024];
    u.lpszHostName = host; u.dwHostNameLength = 256; u.lpszUrlPath = path; u.dwUrlPathLength = 1024;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &u)) return false;
    bool safe = u.nScheme == INTERNET_SCHEME_HTTPS;
    if (!safe && lstrcmpW(host, L"127.0.0.1")) { SetLastError(ERROR_WINHTTP_UNRECOGNIZED_SCHEME); return false; }
    HINTERNET s = WinHttpOpen(L"BFME2Smooth", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, 0, 0, 0), c = 0, r = 0;
    if (!s) return false;
    WinHttpSetTimeouts(s, 2000, 2000, 3000, 4000);
    bool good = (c = WinHttpConnect(s, host, u.nPort, 0)) != 0
        && (r = WinHttpOpenRequest(c, L"GET", path, 0, 0, 0, WINHTTP_FLAG_REFRESH | (safe ? WINHTTP_FLAG_SECURE : 0))) != 0
        && WinHttpSendRequest(r, 0, 0, 0, 0, 0, 0) && WinHttpReceiveResponse(r, 0);
    DWORD status = 0, n = sizeof status, start = GetTickCount();
    good = good && WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, 0, &status, &n, 0);
    if (good && status != 200) { SetLastError(status); good = false; }
    out->clear();
    while (good)
    {
        char b[16384]; DWORD got = 0;
        good = WinHttpReadData(r, b, sizeof b, &got) != 0;
        if (!good || !got) break;
        out->append(b, got);
        if (out->size() > most || GetTickCount() - start > patience) { SetLastError(ERROR_WINHTTP_TIMEOUT); good = false; }
    }
    DWORD e = GetLastError();
    if (r) WinHttpCloseHandle(r); if (c) WinHttpCloseHandle(c); WinHttpCloseHandle(s);
    SetLastError(e); return good;
}

struct Item { string name, remote; size_t size; BYTE hash[32]; };
struct List { int number = 0; string version; vector<Item> items; };

static bool Plain(const string &s) { if (s.empty() || s.size() > 60 || s[0] == '.') return false; for (char c : s) if (!isalnum((BYTE)c) && c != '.' && c != '-' && c != '_') return false; return s.find("..") == string::npos; }

static bool Read(const string &text, List *l)
{
    size_t i = 0; bool first = true;
    while (i < text.size())
    {
        size_t e = text.find('\n', i); if (e == string::npos) return false;
        string s = text.substr(i, e - i); i = e + 1;
        char a[80], b[80], h[80]; unsigned n;
        if (first) { if (s != "BFME2Smooth 1") return false; first = false; }
        else if (sscanf(s.c_str(), "number %u", &n) == 1) l->number = (int)n;
        else if (sscanf(s.c_str(), "version %60s", a) == 1) l->version = a;
        else if (sscanf(s.c_str(), "file %60s %60s %u %64s", a, b, &n, h) == 4)
        {
            Item f; f.name = a; f.remote = b; f.size = n;
            if ((f.name != "core.dll" && f.name != "refresh.exe") || !Plain(f.remote) || !Plain(f.name) || !n || n > (16u << 20) || !Hex(h, f.hash, 32)) return false;
            l->items.push_back(f);
        }
        else return false;
    }
    return l->number > 0 && Plain(l->version) && !l->items.empty() && l->items.size() <= 2;
}

static bool Save(const wstring &name, const string &data)
{
    HANDLE f = CreateFileW(name.c_str(), GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0); DWORD n = 0;
    if (f == INVALID_HANDLE_VALUE) return false;
    bool good = WriteFile(f, data.data(), (DWORD)data.size(), &n, 0) && n == data.size() && FlushFileBuffers(f);
    DWORD e = GetLastError(); CloseHandle(f); SetLastError(e); return good;
}
static bool Exists(const wstring &f) { return GetFileAttributesW(f.c_str()) != INVALID_FILE_ATTRIBUTES; }
static wstring Wide(const string &s) { return wstring(s.begin(), s.end()); }

static int Run()
{
    wchar_t w[1024]; DWORD n = GetModuleFileNameW(0, w, 1024);
    while (n && w[n - 1] != L'\\' && w[n - 1] != L'/') n--;
    g_here.assign(w, n);
    GetPrivateProfileStringW(L"update", L"from", L"", w, 1024, (g_here + L"..\\BFME2Smooth.ini").c_str());
    wstring from = w;
    if (from.empty() || !GetPrivateProfileIntW(L"update", L"auto", 1, (g_here + L"..\\BFME2Smooth.ini").c_str())) return 0;
    if (from.back() != L'/') from += L'/';

    for (const wchar_t *f : {L"core.dll.old", L"refresh.exe.old", L"core.dll.new", L"refresh.exe.new"}) if (Exists(g_here + L"core.dll")) DeleteFileW((g_here + f).c_str());
    int have = Exists(g_here + L"core.dll") ? (int)GetPrivateProfileIntW(L"installed", L"number", 0, (g_here + L"installed.ini").c_str()) : 0;

    string text;
    if (!Get(from + L"version.txt", 65536, 5000, &text)) { Say("could not look for a new version (error %lu), playing with what is here", GetLastError()); return 0; }
    size_t at = text.rfind("\nsignature "); BYTE signature[64];
    string last = at == string::npos ? "" : text.substr(at + 11);
    while (!last.empty() && (last.back() == '\n' || last.back() == '\r')) last.pop_back();
    if (at == string::npos || !Hex(last, signature, 64) || !Signed(text.substr(0, at + 1), signature)) { Say("the list of versions is not signed by the maker of this mod, ignored"); return 0; }
    List l;
    if (!Read(text.substr(0, at + 1), &l)) { Say("the list of versions can't be read, this mod may be too old. Get the new package"); return 0; }
    if (l.number <= have) { Say("up to date"); return 0; }

    for (Item &f : l.items)
    {
        string data; BYTE hash[32];
        if (!Get(from + Wide(f.remote), f.size, 30000, &data)) { Say("version %s is there, but could not be fetched (error %lu). Next time", l.version.c_str(), GetLastError()); return 0; }
        if (data.size() != f.size || !Sha256(data, hash) || memcmp(hash, f.hash, 32)) { Say("version %s is there, but a file did not arrive whole. Next time", l.version.c_str()); return 0; }
        if (!Save(g_here + Wide(f.name) + L".new", data)) { Say("version %s is there, but Windows doesn't let us write here (error %lu). Run Install.cmd again", l.version.c_str(), GetLastError()); return 0; }
    }
    // everything is here and checked: swap. A file that is in use can be renamed, but not overwritten
    vector<wstring> done; bool good = true;
    for (Item &f : l.items)
    {
        wstring p = g_here + Wide(f.name);
        if (Exists(p) && !MoveFileExW(p.c_str(), (p + L".old").c_str(), MOVEFILE_REPLACE_EXISTING)) { good = false; break; }
        done.push_back(p);
        if (!MoveFileExW((p + L".new").c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING)) { good = false; break; }
    }
    DWORD e = GetLastError();
    if (!good)
    {
        for (wstring &p : done) if (Exists(p + L".old")) MoveFileExW((p + L".old").c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING);
        Say("version %s could not be put in place (error %lu)", l.version.c_str(), e); return 0;
    }
    wsprintfW(w, L"%d", l.number);
    WritePrivateProfileStringW(L"installed", L"number", w, (g_here + L"installed.ini").c_str());
    Say("updated to version %s", l.version.c_str());
    return 1;
}
int WINAPI wWinMain(HINSTANCE, HINSTANCE, wchar_t *, int) { return Run(); }
