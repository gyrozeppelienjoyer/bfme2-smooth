// BFME2 Smooth - the game's LAN, carried over Steam.
//
// The game only knows players by address and port, and finds them by calling out to everybody on the local network. So every
// player gets a made-up address, worked out from the Steam account, the same on every PC. What the game sends to such an
// address goes to that friend through Steam; what it sends to everybody goes to all friends who have the LAN menu open, too.
// What arrives is handed to the game as if it came from the network. The real network is not used at all.
//
// Steam is only asked when the player opens the LAN menu. Only Steam friends who run this mod are talked to.
// The functions come from Valve's steam_api.dll (Steamworks SDK), which is not part of this mod. Names and layouts are from
// Valve's public headers (isteamnetworkingmessages.h, steamnetworkingtypes.h, steam_api_flat.h).
#pragma once
#include <windows.h>
#include <winsock.h>
#include <string.h>
#pragma comment(lib, "advapi32.lib")

typedef unsigned long long SteamId;

#pragma pack(push, 1)
struct SteamIdentity { int type = 16, size = 8; union { SteamId id; BYTE room[128]; }; SteamIdentity(SteamId who = 0) { memset(room, 0, sizeof room); id = who; } };
#pragma pack(pop)
static_assert(sizeof(SteamIdentity) == 136, "layout");
struct SteamMessage { const void *data; int size; DWORD connection; SteamIdentity from; };      // the rest is not used
struct SteamGame { unsigned long long game; DWORD ip; WORD port, query; SteamId lobby; };
static_assert(sizeof(SteamGame) == 24, "layout");

struct SteamApi
{
    int(__cdecl *initFlat)(char *) = 0; bool(__cdecl *init)() = 0; void(__cdecl *callbacks)() = 0;
    void *(__cdecl *user)() = 0, *(__cdecl *friends)() = 0, *(__cdecl *messages)() = 0, *(__cdecl *utils)() = 0;
    SteamId(__cdecl *me)(void *) = 0;
    int(__cdecl *friendCount)(void *, int) = 0; SteamId(__cdecl *friendAt)(void *, int, int) = 0;
    bool(__cdecl *friendGame)(void *, SteamId, SteamGame *) = 0;
    const char *(__cdecl *friendNote)(void *, SteamId, const char *) = 0; bool(__cdecl *note)(void *, const char *, const char *) = 0;
    void(__cdecl *askNote)(void *, SteamId) = 0;
    int(__cdecl *send)(void *, const SteamIdentity &, const void *, DWORD, int, int) = 0;
    int(__cdecl *receive)(void *, int, SteamMessage **, int) = 0; void(__cdecl *release)(SteamMessage *) = 0;
    void(__cdecl *relay)(void *) = 0;

    template <class F> static bool Get(HMODULE m, F &f, const char *name) { f = (F)GetProcAddress(m, name); return f != 0; }
    // the number at the end of these names goes up with new versions of the file
    static bool Newest(HMODULE m, void *(__cdecl *&f)(), const char *name, int from, int to)
    {
        for (int v = from; v >= to; v--) { char s[80]; wsprintfA(s, "%s_v%03d", name, v); if (Get(m, f, s)) return true; }
        return false;
    }
    bool Load(const wchar_t *file)
    {
        HMODULE m = LoadLibraryW(file);
        if (!m) return false;
        Get(m, initFlat, "SteamAPI_InitFlat"); Get(m, init, "SteamAPI_Init");
        return (initFlat || init) && Get(m, callbacks, "SteamAPI_RunCallbacks")
            && Newest(m, user, "SteamAPI_SteamUser", 40, 17) && Newest(m, friends, "SteamAPI_SteamFriends", 40, 15)
            && Newest(m, messages, "SteamAPI_SteamNetworkingMessages_SteamAPI", 2, 2) && Newest(m, utils, "SteamAPI_SteamNetworkingUtils_SteamAPI", 9, 3)
            && Get(m, me, "SteamAPI_ISteamUser_GetSteamID") && Get(m, friendCount, "SteamAPI_ISteamFriends_GetFriendCount")
            && Get(m, friendAt, "SteamAPI_ISteamFriends_GetFriendByIndex") && Get(m, friendGame, "SteamAPI_ISteamFriends_GetFriendGamePlayed")
            && Get(m, friendNote, "SteamAPI_ISteamFriends_GetFriendRichPresence") && Get(m, note, "SteamAPI_ISteamFriends_SetRichPresence")
            && Get(m, askNote, "SteamAPI_ISteamFriends_RequestFriendRichPresence")
            && Get(m, send, "SteamAPI_ISteamNetworkingMessages_SendMessageToUser") && Get(m, receive, "SteamAPI_ISteamNetworkingMessages_ReceiveMessagesOnChannel")
            && Get(m, release, "SteamAPI_SteamNetworkingMessage_t_Release") && Get(m, relay, "SteamAPI_ISteamNetworkingUtils_InitRelayNetworkAccess");
    }
};

struct SteamLan
{
    enum { kApp = 480, kChannel = 86, kPeers = 16, kLines = 8, kRoom = 256, kMost = 1400 };     // kMost: the game sends at most 1038 bytes
    SteamApi api;
    const wchar_t *file = 0;                        // where Valve's file is
    void (*log)(const char *fmt, ...) = 0;
    int friendsHere = 0;                            // friends we are connected with

    SteamLan() { InitializeSRWLock(&lock); }

    // The LAN menu is opened. Connects to Steam if that hasn't happened yet. False: play on the real network, as before.
    bool Open()
    {
        if (online) return true;
        if (thread) { if (WaitForSingleObject(thread, 0) != WAIT_OBJECT_0) return false; CloseHandle(thread); thread = 0; }     // still trying
        if (!ready) ready = CreateEventW(0, TRUE, FALSE, 0);
        ResetEvent(ready);
        thread = CreateThread(0, 0, [](void *me) -> DWORD { ((SteamLan *)me)->Run(); return 0; }, this, 0, 0);
        if (thread) WaitForSingleObject(ready, 8000);
        return online;
    }
    DWORD Address() const { return ip; }

    // Steam only talks to programs with the same rights as itself. Windows starts everything in XP mode as administrator.
    static bool Admin()
    {
        HANDLE t; TOKEN_ELEVATION e = {}; DWORD n = 0;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &t)) return false;
        bool yes = GetTokenInformation(t, TokenElevation, &e, sizeof e, &n) && e.TokenIsElevated;
        CloseHandle(t); return yes;
    }

    // The same account gives the same address everywhere: 10.x.x.1 to 10.x.x.254.
    static DWORD AddressOf(SteamId id)
    {
        DWORD h = (DWORD)id * 2654435761u; h ^= h >> 15; h %= 254u * 65536u;
        return 10u << 24 | (h / 254) << 8 | (1 + h % 254);
    }

    // ---- what the game asks Windows for; anything that isn't ours goes to the real network ----

    int Bind(SOCKET s, const sockaddr *a, int n)
    {
        const sockaddr_in *in = (const sockaddr_in *)a;
        {
            Guard g(lock);
            Forget(s);
            if (!online || n < (int)sizeof *in || ntohl(in->sin_addr.s_addr) != ip) goto real;
            Line *free = 0; WORD port = ntohs(in->sin_port);
            for (Line &l : lines)
            {
                int kind, size = sizeof kind;
                if (l.used && getsockopt(l.s, SOL_SOCKET, SO_TYPE, (char *)&kind, &size)) l.used = false;      // closed in the meantime
                if (l.used && l.port == port) { SetLastError(WSAEADDRINUSE); return -1; }
                if (!l.used) free = &l;
            }
            if (!free) { SetLastError(WSAENOBUFS); return -1; }
            // the game's socket stays a real one, but nobody can reach it
            sockaddr_in here = {}; here.sin_family = AF_INET; here.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            if (::bind(s, (sockaddr *)&here, sizeof here)) return -1;
            free->s = s; free->port = port; free->first = free->count = 0; free->used = true;
            return 0;
        }
    real:
        return ::bind(s, a, n);
    }

    int Name(SOCKET s, sockaddr *a, int *n)
    {
        {
            Guard g(lock);
            if (Line *l = Of(s)) { Fill(a, n, ip, l->port); return 0; }
        }
        return getsockname(s, a, n);
    }

    int Send(SOCKET s, const char *data, int size, int flags, const sockaddr *to, int n)
    {
        {
            Guard g(lock);
            Line *l = Of(s);
            if (!l) goto real;
            if (size < 0 || size > kMost) { SetLastError(WSAEMSGSIZE); return -1; }
            DWORD dest = ntohl(((const sockaddr_in *)to)->sin_addr.s_addr); WORD port = ntohs(((const sockaddr_in *)to)->sin_port);
            bool all = dest == INADDR_BROADCAST || dest == (10u << 24 | 0xFFFFFF);
            BYTE b[sizeof(Head) + kMost]; Head h = {{'B', '2', kVersion, 1}, l->port, port};
            memcpy(b, &h, sizeof h); memcpy(b + sizeof h, data, size);
            if (all || dest == ip) Deliver(ip, h, data, size);                  // a call to everybody also comes back to the caller
            for (Peer &p : peers) if (p.id && (all || p.ip == dest)) { To(p, b, sizeof h + size); sent++; }
            return size;
        }
    real:
        return sendto(s, data, size, flags, to, n);
    }

    int Receive(SOCKET s, char *data, int size, int flags, sockaddr *from, int *n)
    {
        {
            Guard g(lock);
            Line *l = Of(s);
            if (!l) goto real;
            Fetch();
            if (!l->count) { SetLastError(WSAEWOULDBLOCK); return -1; }
            Packet &p = l->box[l->first];
            l->first = (l->first + 1) % kRoom; l->count--;
            if (from && n) Fill(from, n, p.ip, p.port);
            if (p.size > size) { memcpy(data, p.data, size); SetLastError(WSAEMSGSIZE); return -1; }
            memcpy(data, p.data, p.size);
            return p.size;
        }
    real:
        return recvfrom(s, data, size, flags, from, n);
    }

    void Close(SOCKET s) { Guard g(lock); Forget(s); }      // the game is about to close it

    // ---- friends; runs on its own thread, twice a second ----

    bool Connect()
    {
        SetEnvironmentVariableA("SteamAppId", "480"); SetEnvironmentVariableA("SteamGameId", "480");
        char why[1024] = "";
        bool good = api.initFlat ? api.initFlat(why) == 0 : api.init();
        why[sizeof why - 1] = 0;
        if (!good) { if (log) log("steam play: Steam said no (%s). Is it running?", why[0] ? why : "no reason given"); if (log && Admin()) log("steam play: the game runs as administrator (XP mode does that), Steam doesn't like it"); return false; }
        user = api.user(); friends = api.friends(); messages = api.messages(); void *utils = api.utils();
        if (!user || !friends || !messages) { if (log) log("steam play: Steam is missing a part"); return false; }
        if (utils) api.relay(utils);
        me = api.me(user); ip = AddressOf(me);
        api.note(friends, "bfme2smooth", "1");
        if (log) log("steam play: connected, our address is 10.%lu.%lu.%lu", ip >> 16 & 255, ip >> 8 & 255, ip & 255);
        online = true;
        return true;
    }

    void Look(DWORD now)
    {
        api.callbacks();
        if (!looked || now - lookedAt >= 2000)      // who is there?
        {
            looked = true; lookedAt = now;
            int n = api.friendCount(friends, 4);    // 4 = the normal friends list
            for (int i = 0; i < n && i < 2000; i++)
            {
                SteamId id = api.friendAt(friends, i, 4); SteamGame g = {};
                if (!id || id == me || !api.friendGame(friends, id, &g) || (g.game & 0xFFFFFF) != kApp) continue;
                const char *v = api.friendNote(friends, id, "bfme2smooth");
                if (!v || !*v) { api.askNote(friends, id); continue; }          // plays something else under that number, or not known yet
                if (strcmp(v, "1")) { if (!wrongVersion && log) log("steam play: a friend has another version of this mod"); wrongVersion = true; continue; }
                Guard lk(lock); Meet(id, now);
            }
        }
        Guard g(lock);
        time = now;
        if (!greeted || now - greetedAt >= 2000)    // keeps the connection open. Steam also takes it as "I want to hear from you"
        {
            greeted = true; greetedAt = now;
            Head h = {{'B', '2', kVersion, 0}, 0, 0};
            for (Peer &p : peers) if (p.id) To(p, &h, sizeof h);
        }
        Fetch();
        int here = 0;
        for (Peer &p : peers)
        {
            if (!p.id) continue;
            if (now - p.seen > 30000 && (!p.met || now - p.heard > 30000)) { if (log) log("steam play: a friend has left"); p = Peer(); continue; }
            here += p.met;
        }
        if (here != friendsHere && log) log("steam play: connected with %d friend%s", here, here == 1 ? "" : "s");
        friendsHere = here;
    }

    unsigned sent = 0, got = 0, lost = 0;           // packets, for the log

private:
    enum { kVersion = 1 };
    struct Head { BYTE mark[4]; WORD from, to; };                               // mark: B 2 version kind (0 = hello, 1 = for the game)
    struct Peer { SteamId id = 0; DWORD ip = 0, seen = 0, heard = 0; bool met = false; };
    struct Packet { DWORD ip; WORD port; short size; char data[kMost]; };
    struct Line { SOCKET s; WORD port; bool used = false; int first = 0, count = 0; Packet box[kRoom]; };
    struct Guard { SRWLOCK &l; explicit Guard(SRWLOCK &k) : l(k) { AcquireSRWLockExclusive(&l); } ~Guard() { ReleaseSRWLockExclusive(&l); } };

    SRWLOCK lock;
    HANDLE thread = 0, ready = 0;
    volatile bool online = false;
    void *user = 0, *friends = 0, *messages = 0;
    SteamId me = 0; DWORD ip = 0;
    Peer peers[kPeers]; Line lines[kLines];
    bool looked = false, greeted = false, wrongVersion = false, sameAddress = false; DWORD lookedAt = 0, greetedAt = 0, time = 0;

    void Run()
    {
        if (!loaded && !(loaded = api.Load(file))) { if (log) log("steam play: steam_api.dll is missing or too old, the real network is used"); SetEvent(ready); return; }
        bool good = Connect();
        SetEvent(ready);
        while (good) { Look(GetTickCount()); Sleep(friendsHere || !looked ? 100 : 250); }
    }
    bool loaded = false;

    Line *Of(SOCKET s) { for (Line &l : lines) if (l.used && l.s == s) return &l; return 0; }
    void Forget(SOCKET s) { if (Line *l = Of(s)) l->used = false; }
    static void Fill(sockaddr *a, int *n, DWORD ip, WORD port)
    {
        sockaddr_in in = {}; in.sin_family = AF_INET; in.sin_addr.s_addr = htonl(ip); in.sin_port = htons(port);
        if (*n >= (int)sizeof in) { memcpy(a, &in, sizeof in); *n = sizeof in; }
    }

    void Meet(SteamId id, DWORD now)
    {
        Peer *free = 0;
        for (Peer &p : peers) { if (p.id == id) { p.seen = now; return; } if (!p.id && !free) free = &p; }
        DWORD a = AddressOf(id); bool taken = a == ip;
        for (Peer &p : peers) taken = taken || (p.id && p.ip == a);
        if (taken || !free) { if (!sameAddress && log) log(taken ? "steam play: two players have the same address, one is left out" : "steam play: too many friends"); sameAddress = true; return; }
        free->id = id; free->ip = a; free->seen = free->heard = now; free->met = false;
        if (log) log("steam play: found a friend, address 10.%lu.%lu.%lu", a >> 16 & 255, a >> 8 & 255, a & 255);
    }

    // 33: as it comes, no waiting for more, and open the connection again if it broke. Lost packets are the game's business.
    void To(Peer &p, const void *data, int size) { api.send(messages, SteamIdentity(p.id), data, size, 33, kChannel); }

    void Fetch()                                    // takes what Steam has for us
    {
        if (!online) return;
        SteamMessage *m[32]; int n;
        do
        {
            n = api.receive(messages, kChannel, m, 32);
            for (int i = 0; i < n; i++)
            {
                Peer *who = 0; Head h;
                if (m[i]->from.type == 16) for (Peer &p : peers) if (p.id && p.id == m[i]->from.id) who = &p;
                if (who && m[i]->size >= (int)sizeof h && m[i]->size <= (int)sizeof h + kMost)
                {
                    memcpy(&h, m[i]->data, sizeof h);
                    if (h.mark[0] == 'B' && h.mark[1] == '2' && h.mark[2] == kVersion)
                    {
                        who->heard = time; who->met = true;
                        if (h.mark[3] == 1) { got++; Deliver(who->ip, h, (const char *)m[i]->data + sizeof h, m[i]->size - sizeof h); }
                    }
                }
                api.release(m[i]);
            }
        } while (n == 32);
    }

    void Deliver(DWORD from, const Head &h, const char *data, int size)
    {
        for (Line &l : lines)
        {
            if (!l.used || l.port != h.to) continue;
            if (l.count == kRoom) { lost++; return; }                           // full: drop it, as a network would
            Packet &p = l.box[(l.first + l.count++) % kRoom];
            p.ip = from; p.port = h.from; p.size = (short)size; memcpy(p.data, data, size);
            return;
        }
    }
};
