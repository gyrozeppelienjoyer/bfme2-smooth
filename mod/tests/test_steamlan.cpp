// The game's LAN over Steam: several players in one program. The functions of Steam are replaced by simple ones that hand
// messages around in memory; no Steam is contacted. Sockets are real ones, used in the same order as the game does.
#include <stdio.h>
#include <stdarg.h>
#include <deque>
#include <vector>
#include <map>
#include <set>
#include <string>
#include "../src/steamlan.h"

static int g_failed;
static void Check(const char *what, bool ok) { printf("%-76s %s\n", what, ok ? "ok" : "WRONG"); if (!ok) g_failed++; }
static std::string g_said;
static void Say(const char *f, ...) { char b[600]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a); g_said += b; g_said += "\n"; }

// ---- the stand-in ----
struct Account
{
    SteamId id; std::vector<SteamId> friends; std::string note; unsigned long long game = 480; bool running = false;
    std::deque<std::pair<SteamId, std::string>> inbox; std::set<SteamId> accepted;      // whom we have written to
    int asked = 0;
};
static std::map<SteamId, Account> g_all; static int g_messages; static bool g_down;
static Account *A(void *p) { return (Account *)p; }
template <int N> struct Who { static Account *me; static void *__cdecl Get() { return me; } }; template <int N> Account *Who<N>::me;

static SteamApi Fake()
{
    SteamApi a;
    a.initFlat = [](char *why) -> int { if (g_down) { strcpy(why, "no Steam client"); return 2; } return 0; };
    a.callbacks = [] {};
    a.me = [](void *p) -> SteamId { A(p)->running = true; return A(p)->id; };
    a.friendCount = [](void *p, int f) -> int { return f == 4 ? (int)A(p)->friends.size() : 0; };
    a.friendAt = [](void *p, int i, int) -> SteamId { return A(p)->friends[i]; };
    a.friendGame = [](void *, SteamId id, SteamGame *g) -> bool { Account &f = g_all[id]; if (!f.running) return false; memset(g, 0, sizeof *g); g->game = f.game; return true; };
    a.friendNote = [](void *, SteamId id, const char *k) -> const char * { return strcmp(k, "bfme2smooth") ? "" : g_all[id].note.c_str(); };
    a.note = [](void *p, const char *, const char *v) -> bool { A(p)->note = v; return true; };
    a.askNote = [](void *p, SteamId) { A(p)->asked++; };
    a.send = [](void *p, const SteamIdentity &to, const void *d, DWORD n, int flags, int channel) -> int
    {
        if (to.type != 16 || to.size != 8 || channel != 86 || flags != 33) { Check("Steam: called the right way", false); return 8; }
        A(p)->accepted.insert(to.id); g_all[to.id].inbox.push_back({A(p)->id, std::string((const char *)d, n)}); return 1;
    };
    a.receive = [](void *p, int channel, SteamMessage **out, int most) -> int
    {
        int n = 0; Account *m = A(p); if (channel != 86) return -1;
        for (size_t i = 0; i < m->inbox.size() && n < most;)        // nothing arrives from people we never wrote to
        {
            if (!m->accepted.count(m->inbox[i].first)) { i++; continue; }
            SteamMessage *s = new SteamMessage; char *d = new char[m->inbox[i].second.size() + 1]; memcpy(d, m->inbox[i].second.data(), m->inbox[i].second.size());
            s->data = d; s->size = (int)m->inbox[i].second.size(); s->from = SteamIdentity(m->inbox[i].first); g_messages++;
            out[n++] = s; m->inbox.erase(m->inbox.begin() + i);
        }
        return n;
    };
    a.release = [](SteamMessage *m) { delete[] (const char *)m->data; delete m; g_messages--; };
    a.relay = [](void *) {};
    return a;
}
template <int N> static void Seat(SteamLan &s, SteamId id)
{
    Who<N>::me = &g_all[id]; g_all[id].id = id; s.api = Fake(); s.log = Say;
    s.api.user = s.api.friends = s.api.messages = s.api.utils = Who<N>::Get;
}

// ---- the game's class for the network, step by step as in its code ----
struct Udp
{
    SteamLan &l; SOCKET s = INVALID_SOCKET; DWORD ip = 0; WORD port = 0;
    explicit Udp(SteamLan &k) : l(k) {}
    int Bind(DWORD a, WORD p)
    {
        sockaddr_in in = {}; in.sin_family = AF_INET; in.sin_port = htons(p); in.sin_addr.s_addr = htonl(a);
        s = socket(AF_INET, SOCK_DGRAM, 0);
        if (l.Bind(s, (sockaddr *)&in, sizeof in)) { int e = WSAGetLastError(); closesocket(s); s = INVALID_SOCKET; return e; }
        int n = sizeof in; l.Name(s, (sockaddr *)&in, &n); ip = ntohl(in.sin_addr.s_addr); port = ntohs(in.sin_port);
        u_long on = 1; ioctlsocket(s, FIONBIO, &on); return 0;
    }
    int Write(const std::string &d, DWORD a, WORD p) { sockaddr_in in = {}; in.sin_family = AF_INET; in.sin_port = htons(p); in.sin_addr.s_addr = htonl(a); return l.Send(s, d.data(), (int)d.size(), 0, (sockaddr *)&in, sizeof in); }
    std::string Read(DWORD *a = 0, WORD *p = 0, int room = 1038)
    {
        std::vector<char> b(room); sockaddr_in in = {}; int n = sizeof in; int r = l.Receive(s, b.data(), room, 0, (sockaddr *)&in, &n);
        if (r < 0) return WSAGetLastError() == WSAEWOULDBLOCK ? "" : "error";
        if (a) *a = ntohl(in.sin_addr.s_addr); if (p) *p = ntohs(in.sin_port);
        return std::string(b.data(), r);
    }
    void Close() { if (s == INVALID_SOCKET) return; l.Close(s); closesocket(s); s = INVALID_SOCKET; }
};

int wmain(int argc, wchar_t **argv)
{
    if (argc > 1)       // only loads Valve's file and looks up the functions; doesn't connect to Steam
    {
        OSVERSIONINFOA v = {sizeof v}; GetVersionExA(&v); printf("Windows says it is %lu.%lu\n", v.dwMajorVersion, v.dwMinorVersion);
        SteamApi real; bool ok = real.Load(argv[1]); printf("Valve's file: %s (error %lu)\n", ok ? "loaded, every function is there" : "NOT USABLE", ok ? 0 : GetLastError());
        return !ok;
    }
    WSADATA w; WSAStartup(0x0101, &w);
    const SteamId idA = 0x0110000100000000ull + 12345678, idB = 0x0110000100000000ull + 98765432, idC = 0x0110000100000000ull + 5551212, idX = 0x0110000100000000ull + 777;
    static SteamLan a, b, c;
    Seat<0>(a, idA); Seat<1>(b, idB); Seat<2>(c, idC);
    g_all[idA].friends = {idB, idX, idC}; g_all[idB].friends = {idA, idC}; g_all[idC].friends = {idA, idB};
    g_all[idX].id = idX; g_all[idX].running = true;                             // a friend who plays something else under 480

    Check("address: the same for the same account, different for others", SteamLan::AddressOf(idA) == SteamLan::AddressOf(idA) && SteamLan::AddressOf(idA) != SteamLan::AddressOf(idB));
    bool range = true; std::set<DWORD> seen; int twice = 0;
    for (DWORD i = 1; i < 200000; i++) { DWORD x = SteamLan::AddressOf(0x0110000100000000ull + i * 7919ull); range = range && x >> 24 == 10 && (x & 255) >= 1 && (x & 255) <= 254; twice += !seen.insert(x).second; }
    printf("    of 200000 accounts, %d share an address with another one\n", twice);
    Check("address: always 10.x.x.1 to 10.x.x.254", range);
    Check("address: for 8 players a clash is very unlikely", twice < 2400);      // about 1 in 600,000 for 8 players

    // without Steam everything goes to the real network
    g_down = true; Check("no Steam: says so", !a.Connect() && a.Address() == 0 && g_said.find("no Steam client") != std::string::npos);
    { Udp u(a), v(a); Check("no Steam: real network", u.Bind(INADDR_LOOPBACK, 38086) == 0 && v.Bind(INADDR_LOOPBACK, 38087) == 0 && u.ip == INADDR_LOOPBACK);
      u.Write("real", INADDR_LOOPBACK, 38087); Sleep(30); Check("no Steam: packets arrive", v.Read() == "real"); u.Close(); v.Close(); }
    g_down = false; g_said.clear();

    Check("connects", a.Connect() && b.Connect() && c.Connect());
    DWORD t = GetTickCount(); auto look = [&](int ms) { t += ms; a.Look(t); b.Look(t); c.Look(t); };
    for (int i = 0; i < 5; i++) look(1000);
    Check("friends: everybody has found the two others", a.friendsHere == 2 && b.friendsHere == 2 && c.friendsHere == 2);
    Check("friends: somebody in another program is left alone", g_all[idX].inbox.empty() && g_all[idA].asked > 0);

    // the LAN menu: everybody on port 8086
    Udp la(a), lb(b), lc(c);
    Check("menu: opens its port", la.Bind(a.Address(), 8086) == 0 && lb.Bind(b.Address(), 8086) == 0 && lc.Bind(c.Address(), 8086) == 0);
    Check("menu: the game sees the made-up address and port", la.ip == a.Address() && la.port == 8086);
    { Udp again(a); Check("menu: a port that is taken is refused", again.Bind(a.Address(), 8086) == WSAEADDRINUSE); }
    Check("menu: nothing there yet", la.Read().empty() && lb.Read().empty());
    Check("call to everybody: sent", la.Write("who is there?", INADDR_BROADCAST, 8086) == 13);
    DWORD ip = 0; WORD port = 0;
    Check("call to everybody: reaches B, with A's address", lb.Read(&ip, &port) == "who is there?" && ip == a.Address() && port == 8086);
    Check("call to everybody: reaches C", lc.Read() == "who is there?");
    Check("call to everybody: comes back to A, as on a network", la.Read(&ip) == "who is there?" && ip == a.Address());
    lb.Write("join", ip, port); Check("answer: only A gets it", la.Read(&ip) == "join" && ip == b.Address() && lc.Read().empty() && lb.Read().empty());
    std::string all; for (int i = 0; i < 1038; i++) all += (char)(i * 7);
    lb.Write(all, a.Address(), 8086); Check("largest packet of the game, every byte", la.Read() == all);
    lb.Write("12345678", a.Address(), 8086); Check("too small a buffer: an error, as on a network", la.Read(0, 0, 4) == "error" && la.Read().empty());
    Check("to somebody unknown: nothing happens", lb.Write("x", 10u << 24 | 0x010203, 8086) == 1);

    // the match: port 8094, while the menu is still open
    Udp ma(a), mb(b); Check("match: opens its port", ma.Bind(a.Address(), 8094) == 0 && mb.Bind(b.Address(), 8094) == 0);
    bool order = true;
    for (int i = 0; i < 200; i++) { char s[20]; sprintf(s, "turn %d", i); ma.Write(s, b.Address(), 8094); mb.Write(s, a.Address(), 8094); order = order && mb.Read() == s && ma.Read() == s; }
    Check("match: 200 turns in both directions", order);
    Check("match: the menu doesn't see them", la.Read().empty() && lb.Read().empty());
    for (int i = 0; i < 300; i++) ma.Write("flood", b.Address(), 8094);
    int n = 0; while (!mb.Read().empty()) n++;
    Check("match: too much at once is dropped, the rest arrives", n == 256 && b.lost == 44);
    mb.Close(); ma.Write("late", b.Address(), 8094); look(100); Check("match: closed, late packets vanish", mb.Bind(b.Address(), 8094) == 0 && mb.Read().empty());
    { closesocket(mb.s); mb.s = INVALID_SOCKET; Check("port: free again even if the game closed it differently", mb.Bind(b.Address(), 8094) == 0); }

    // rubbish
    g_all[idA].inbox.push_back({idB, "B2"}); g_all[idA].inbox.push_back({idB, std::string("XX\1\1\0\0\x96\x1f", 8) + "bad"}); g_all[idA].inbox.push_back({idB, std::string("B2\1\1\0\0\x96\x1f", 8) + std::string(3000, 'x')});
    g_all[idA].accepted.insert(idX); g_all[idA].inbox.push_back({idX, std::string("B2\1\1\0\0\x96\x1f", 8) + "stranger"});
    Check("rubbish and strangers are ignored", la.Read().empty());
    Check("other sockets of the game: untouched", [&] { Udp r(a), q(a); bool ok = !r.Bind(INADDR_LOOPBACK, 38088) && !q.Bind(INADDR_LOOPBACK, 38089); r.Write("net", INADDR_LOOPBACK, 38089); Sleep(30); ok = ok && q.Read() == "net"; r.Close(); q.Close(); return ok; }());

    // C leaves; B only drops out of the friends list for a moment, but is still sending
    g_all[idC].running = false; g_all[idB].running = false;
    for (int i = 0; i < 40; i++) { t += 1000; a.Look(t); b.Look(t); mb.Write("still here", a.Address(), 8094); ma.Read(); }
    Check("leaving: C is gone, B stays because he still sends", a.friendsHere == 1);
    mb.Write("ok", a.Address(), 8094); Check("leaving: B still gets through", ma.Read() == "ok");
    Check("memory: every message of Steam was given back", g_messages == 0);
    printf("    log:\n"); for (size_t i = 0, j; (j = g_said.find('\n', i)) != std::string::npos; i = j + 1) printf("      %s\n", g_said.substr(i, j - i).c_str());

    // opening through the menu, with its own thread; the file is missing
    static SteamLan d; d.log = Say; d.file = L"does-not-exist\\steam_api.dll"; g_said.clear(); DWORD before = GetTickCount();
    Check("file missing: real network, and quickly", !d.Open() && GetTickCount() - before < 2000 && g_said.find("missing") != std::string::npos);
    Check("file missing: the next try works the same way", !d.Open());
    for (Udp *u : {&la, &lb, &lc, &ma, &mb}) u->Close();
    printf(g_failed ? "%d WRONG\n" : "all ok\n", g_failed);
    return g_failed;
}
