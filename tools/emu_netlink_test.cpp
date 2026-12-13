// A SAROO Link against an emulator: the Link's whole NetLink path (the same Side as tools/netlink_test.cpp)
// on one end, Kronos's own netlink.c (and its socket and thread layers, unchanged) on the other, TCP on loopback.
// The emulator's side is driven the way a game drives the NetLink's UART: bytes to THR, LSR bit 0, bytes from RBR.
// tools/emu_netlink_test.sh fetches the emulator files and builds this.
#define NETLINK_SIDE_ONLY
#include "netlink_test.cpp"

extern "C" {
#include "cs2.h"
#include "netlink.h"  // Kronos's (tools/emu/build), not firmware/src/netlink.h: that one is already in
Cs2 cs2_area, *Cs2Area = &cs2_area;
void YabSetError(int, const void *) {}
void ScuSendExternalInterrupt12(void) {}
void NetlinkExec(u32 timing);
int NetlinkInit(const char *ip, const char *port);
}

struct Emu {  // the game on the emulated Saturn
    std::string say, heard;
    void turn() {
        NetlinkExec(28636);  // about 1 ms of a 28.6 MHz SH-2
        while (NetlinkReadByte(nullptr, nullptr, 0x95015) & 1) heard += (char)NetlinkReadByte(nullptr, nullptr, 0x95001);
        // 28800 bit/s is about 3 bytes a millisecond. Faster than that, the emulator's thread sends part of what is
        // in its buffer while more arrives, and its netlink.c (Yabause's too) then never rewinds the buffer:
        // `if (inbufferend > bytes)` wants inbufferend - inbufferstart, and at 1024 bytes the data is cut.
        for (int i = 0; i < 3 && !say.empty(); i++) NetlinkWriteByte(nullptr, nullptr, 0x95001, say[0]), say.erase(0, 1);
    }
    bool hears(const char *t) { return heard.find(t) != std::string::npos; }
};
static Emu *e;
static std::string wire;  // what the Link put on the TCP connection
static void (*link_send)(const uint8_t *, size_t, void *);

static bool go(uint32_t ms, std::function<bool()> done) {
    for (uint32_t end = now + ms; now < end; now += 5) {
        b->turn(now);
        for (int i = 0; i < 5; i++) e->turn();
        if (done()) return true;
        usleep(200);
    }
    return false;
}

static void expect(bool ok, const char *what) {
    checks++;
    if (!ok) printf("FAIL  %s\n      emulator heard [%s]\n      link heard [%s]\n", what, e->heard.c_str(), b->heard.c_str()), failed++;
}
#define EXPECT(what) expect(what, #what)

static void talk() {  // a call is up: bulk both ways, then a game's rhythm of small packets answered one by one
    char line[16];
    go(100, [] { return false; });  // the rest of the CONNECT lines
    e->heard = b->heard = "";
    wire = "";
    std::string to_emu = noise(900, 5), to_link = noise(900, 77);
    b->say = to_emu;
    e->say = to_link;
    EXPECT(go(10000, [&] { return e->heard.size() >= to_emu.size() && b->heard.size() >= to_link.size(); }));
    EXPECT(e->heard == to_emu);
    if (e->heard != to_emu) {
        size_t i = 0;
        while (i < e->heard.size() && i < to_emu.size() && e->heard[i] == to_emu[i]) i++;
        printf("      emulator got %zu of %zu bytes, first difference at %zu\n", e->heard.size(), to_emu.size(), i);
        size_t w = wire.find(to_emu.substr(0, 20));
        printf("      the Link put on the wire: %s\n", w != std::string::npos && wire.compare(w, to_emu.size(), to_emu) == 0 ? "all 900 bytes, in order" : "something else");
    }
    EXPECT(b->heard == to_link);
    e->heard = b->heard = "";
    int rounds = 0;
    for (; rounds < 50; rounds++) {
        snprintf(line, sizeof line, "P%03d", rounds);
        b->say = line;
        if (!go(1000, [&] { return e->hears(line); })) break;
        snprintf(line, sizeof line, "Q%03d", rounds);
        e->say = line;
        if (!go(1000, [&] { return b->hears(line); })) break;
    }
    EXPECT(rounds == 50);
}

// argv[1]: "answer" (default), the Link calls the emulator; "call", the emulator calls the Link. One per process:
// the emulator's threads block in accept() and recv() and its netlink.c has no way to stop them cleanly.
int main(int argc, char **argv) {
    signal(SIGPIPE, SIG_IGN);
    bool emu_calls = argc > 1 && !strcmp(argv[1], "call");
    if (argc > 1 && !strcmp(argv[1], "raw")) {  // no Link at all: a plain socket sends the emulator the same 900 bytes
        uint16_t pr = 27000 + getpid() % 2000;
        char port[8];
        snprintf(port, sizeof port, "%u", pr);
        e = new Emu;
        b = new Side(pr + 1);
        int lost = 0;
        NetlinkInit("127.0.0.1", port);
        int s = -1;
        for (int i = 0; i < 100 && s < 0; i++) s = knock(pr), usleep(10000);
        for (int i = 0; i < 2000 && !e->hears("CONNECT"); i++) e->turn(), usleep(100);
        e->heard = "";
        std::string data = noise(900, 5), back;
        bool both = argc > 2;  // "raw both": the emulated game sends at the same time, as in talk()
        size_t up = argc > 4 ? atoi(argv[4]) : 900;  // "raw both 30 2000": the emulated game sends 2000
        if (both) e->say = noise(up, 77);
        fcntl(s, F_SETFL, O_NONBLOCK);
        for (int i = 0, at = 0; i < 20000 && (e->heard.size() < data.size() || (both && back.size() < up)); i++) {
            int piece = argc > 3 ? atoi(argv[3]) : 30, every = argc > 3 ? 1 : 10;  // "raw both 100": 100 bytes every turn
            if (at < (int)data.size() && i % every == 0) send(s, data.data() + at, std::min<int>(piece, data.size() - at), 0), at += piece;
            char got[256];
            ssize_t n = recv(s, got, sizeof got, 0);
            if (n > 0) back.append(got, n);
            e->turn(), usleep(100);
        }
        if (both) printf("  the socket got %zu bytes back, %s\n", back.size(), back == noise(up, 77) ? "intact" : "DAMAGED");
        lost = e->heard != data;
        size_t i = 0;
        while (i < e->heard.size() && i < data.size() && e->heard[i] == data[i]) i++;
        printf("plain socket to the emulator: %s (%zu of %zu bytes, first difference at %zu)\n", lost ? "DATA DAMAGED" : "intact", e->heard.size(), data.size(), i);
        fflush(stdout);
        _exit(0);
    }
    uint16_t pe = 25000 + getpid() % 2000, pb = pe + 1000;
    char line[80], port[8];
    snprintf(port, sizeof port, "%u", pe);
    e = new Emu;
    b = new Side(pb);
    a = b;
    link_send = b->link.modem.to_peer;
    b->link.modem.to_peer = [](const uint8_t *d, size_t n, void *ctx) {
        if (getenv("WIRE_LOG")) fprintf(stderr, "wire %zu at %u\n", n, now);
        wire.append((const char *)d, n), link_send(d, n, ctx);
    };
    EXPECT(NetlinkInit("127.0.0.1", port) == 0);  // the emulator listens on pe, its "Netlink port" setting
    go(50, [] { return false; });
    b->say = "ATE0\r";
    EXPECT(go(2000, [] { return b->hears("OK\r\n"); }));
    b->heard = "";

    if (!emu_calls) {
        // what two players type: ATD with the other one's address, dots as commas, port after a second *
        snprintf(line, sizeof line, "ATDT*127,0,0,1*%u\r", pe);
        b->say = line;
        EXPECT(go(3000, [] { return b->hears("CONNECT 28800") && e->hears("CONNECT"); }));  // the emulator answers by itself
        talk();
        // the Link hangs up the polite way. The emulator's netlink.c never says NO CARRIER: only the Link is checked.
        b->heard = "";
        go(1100, [] { return false; });
        b->say = "+++";
        EXPECT(go(3000, [] { return b->hears("OK\r\n"); }));
        b->say = "ATH\r";
        EXPECT(go(2000, [] { return b->hears("OK\r\n") && b->link.call < 0; }));
    } else {
        snprintf(line, sizeof line, "ATDT*127,0,0,1*%u\r", pb);  // the emulator wants a letter after D: "ATD*..." it misreads
        e->say = line;
        EXPECT(go(3000, [] { return b->hears("RING"); }));
        b->say = "ATA\r";
        EXPECT(go(3000, [] { return b->hears("CONNECT 28800") && e->hears("CONNECT 28800"); }));
        talk();
    }
    const char *way = emu_calls ? "emulator calls the Link" : "Link calls the emulator";
    if (failed) printf("emulator netlink test (%s): %d of %d FAILED\n", way, failed, checks);
    else printf("emulator netlink test (%s): pass (%d checks)\n", way, checks);
    fflush(stdout);
    _exit(failed != 0);
}
