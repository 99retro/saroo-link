// The NetLink path on a computer, end to end minus the hardware: two "Saturns" phone each other.
//
//   game script -> UART model (netuart.v's two 256-byte FIFOs) -> fw-link/src/net.h (the module's "net" command)
//     -> monitor text -> firmware/src/monitor_proto.h (cart_net) -> firmware/src/netlink.h + modem.h -> TCP (loopback)
//
// and the same back up on the other side. Only the UART model and the monitor's framing are stand-ins.
//   c++ -std=c++17 -Wall -o tools/ra/build/netlink_test tools/netlink_test.cpp && tools/ra/build/netlink_test
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <sstream>
#include <string>

#include <arpa/inet.h>

#define HEX 16
struct String : std::string {  // the little of Arduino's String the protocol uses
    using std::string::string;
    String(const std::string &s) : std::string(s) {}
    String(unsigned long v, int base) : std::string(base == 16 ? (std::stringstream() << std::hex << v).str() : std::to_string(v)) {}
    bool startsWith(const char *p) const { return rfind(p, 0) == 0; }
    bool endsWith(const char *p) const { size_t n = strlen(p); return size() >= n && compare(size() - n, n, p) == 0; }
    int indexOf(const char *p) const { return (int)find(p); }
};
static String operator+(const String &a, const char *b) { return String((const std::string &)a + b); }

// netuart.v as the STM32 and the game see it.
struct Uart {
    bool there = true, enabled = false;
    uint8_t lines = 0, mcr = 0;
    std::deque<uint8_t> rx, tx;  // towards the Saturn, from it
};
static Uart *wired;  // the one the monitor below is talking to

struct Reg {
    bool data;
    operator uint32_t() const {
        if (!wired->there) return 0xffff;
        if (!data) return (256 - wired->rx.size()) << 7 | (wired->mcr & 3);
        if (wired->tx.empty()) return 0;
        uint8_t c = wired->tx.front();
        wired->tx.pop_front();
        return 0x8000 | c;
    }
    void operator=(uint32_t v) const {
        if (!data) wired->enabled = v >> 15, wired->lines = v & 15;
        else if (wired->rx.size() < 256) wired->rx.push_back(v);
    }
};
#define NET_STAT (Reg{false})
#define NET_DATA (Reg{true})
#include "../fw-link/src/net.h"

// The monitor: a line in, its echo, the answer and the prompt out (fw-link/src/link.c: mon_cmd, cmd_net).
static std::string answer;

static bool put(const uint8_t *src, uint32_t n) {
    std::string line((const char *)src, n - 1);  // without its \r
    uint8_t out[3 + 255];
    unsigned long ctl;
    int at = 0;
    answer += line + "\r\n";
    uint32_t bytes = sscanf(line.c_str(), "net %lx %n", &ctl, &at) == 1 ? net_visit(ctl, at ? line.c_str() + at : "", out, sizeof out) : 0;
    if (bytes) answer += "DUMP " + std::to_string(bytes) + "\n" + std::string((const char *)out, bytes);
    else answer += "err: no netlink\r\n";
    answer += "SAROO> ";
    return true;
}

static bool get(uint8_t *dst, uint32_t n, uint32_t) {
    if (answer.size() < n) return false;
    if (dst) memcpy(dst, answer.data(), n);
    answer.erase(0, n);
    return true;
}

#include "../firmware/src/monitor_proto.h"
#include "../firmware/src/netlink.h"

struct Side {
    Uart uart;
    NetLink link;
    std::string say, heard;  // what the game still has to send, what it got
    int appetite = 300;      // how many bytes it reads in a turn

    Side(uint16_t port) {
        link.port = port;
        link.ctx = this;
        link.visit = [](uint8_t lines, const uint8_t *out, size_t n, size_t &taken, uint8_t &mcr, uint8_t *in, size_t &in_n, void *ctx) {
            wired = &((Side *)ctx)->uart;
            return cart_net(lines, out, n, taken, mcr, in, in_n);
        };
        netlink_begin(link);
        uart.mcr = 3;  // a game raises DTR and RTS before it talks to the modem
    }
    void turn(uint32_t now) {
        netlink_step(link, now);
        for (int i = 0; i < appetite && !uart.rx.empty(); i++) heard += (char)uart.rx.front(), uart.rx.pop_front();  // the game reads RBR
        while (!say.empty() && uart.tx.size() < 256) uart.tx.push_back(say[0]), say.erase(0, 1);  // and writes THR while there is room
    }
    bool hears(const char *text) { return heard.find(text) != std::string::npos; }
};

static uint32_t now;  // the modems' clock: 5 ms a turn, however fast the turns really go
static Side *a, *b;

static bool run(uint32_t ms, std::function<bool()> done = nullptr) {
    for (uint32_t end = now + ms; now < end; now += 5) {
        a->turn(now), b->turn(now);
        if (done && done()) return true;
        usleep(100);  // loopback TCP needs a moment of real time
    }
    return false;
}

static int failed, checks;
static void check(bool ok, const char *what) {
    checks++;
    if (!ok) printf("FAIL  %s\n      a heard [%s]\n      b heard [%s]\n", what, a->heard.c_str(), b->heard.c_str()), failed++;
}
#define CHECK(what) check(what, #what)

static std::string noise(size_t n, int seed) {
    std::string s;
    for (size_t i = 0; i < n; i++) s += (char)(i * 7 + seed + (i >> 8));
    return s;
}

static int knock(uint16_t port) {  // some other caller: a plain socket
    struct sockaddr_in to = {};
    to.sin_family = AF_INET;
    to.sin_port = htons(port);
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int s = socket(AF_INET, SOCK_STREAM, 0);
    return connect(s, (struct sockaddr *)&to, sizeof to) ? -1 : s;
}

#ifndef NETLINK_SIDE_ONLY  // tools/emu_netlink_test.cpp takes the Side above and brings its own main
int main() {
    signal(SIGPIPE, SIG_IGN);
    uint16_t pa = 23000 + getpid() % 2000, pb = pa + 1;
    char line[80];
    a = new Side(pa), b = new Side(pb);

    // a bitstream without the UART: nothing to visit, and the line code lives with that
    Side *stock = new Side(pa + 2);
    stock->uart.there = false;
    stock->turn(0);
    CHECK(!stock->uart.enabled && stock->link.queued == 0);
    netlink_end(stock->link);

    wired = &a->uart;
    CHECK((uint32_t)NET_STAT == 0x8003);  // idle, DTR and RTS up: the value fpga/top_tb.v reads from the real design (0x8000 with both down)

    // the first visit switches the UART on, with a modem that is there and ready
    run(50);
    CHECK(a->uart.enabled && a->uart.lines == (MODEM_CTS | MODEM_DSR) && b->uart.enabled);
    a->say = b->say = "ATE0\r";
    CHECK(run(2000, [] { return a->hears("OK\r\n") && b->hears("OK\r\n"); }));

    // a calls b's address: b's bell, a's CONNECT (the TCP connection), b answers by hand
    snprintf(line, sizeof line, "ATDT 1*127,0,0,1*%u\r", pb);
    a->say = line;
    CHECK(run(3000, [] { return a->hears("CONNECT 28800") && b->hears("RING"); }));
    CHECK((b->uart.lines & MODEM_RI) && !(b->uart.lines & MODEM_DCD) && (a->uart.lines & MODEM_DCD));
    CHECK(strcmp(netlink_state(a->link), "in a call") == 0 && strcmp(netlink_state(b->link), "ringing") == 0);
    b->say = "ATA\r";
    CHECK(run(2000, [] { return b->hears("CONNECT 28800"); }));
    CHECK((b->uart.lines & MODEM_DCD) && !(b->uart.lines & MODEM_RI));

    // data both ways at once, far more than the FIFOs hold: all of it, in order
    run(50);  // the end of b's CONNECT line
    a->heard = b->heard = "";
    // b's game is slow to read: its FIFO fills, then the Link's queue, then the call itself has to wait
    b->appetite = 3;
    a->say = noise(9000, 3), b->say = noise(2500, 90);
    CHECK(run(60000, [] { return b->heard.size() >= 9000 && a->heard.size() >= 2500; }));
    CHECK(b->heard == noise(9000, 3) && a->heard == noise(2500, 90));
    b->appetite = 300;

    // and at the pace the 256-byte FIFOs allow: 2000 bytes in a few visits, not the 125 that 16 at a time would take
    a->heard = "";
    b->say = noise(2000, 1);
    uint32_t began = now;
    CHECK(run(5000, [] { return a->heard.size() >= 2000; }) && now - began < 60 * 5);

    // a third party finds b engaged
    int other = knock(pb);
    char byte;
    run(200);
    CHECK(other >= 0 && recv(other, &byte, 1, MSG_DONTWAIT) == 0);
    close(other);

    // a leaves the call the polite way: silence, +++, silence, ATH. b loses the carrier.
    a->heard = b->heard = "";
    run(1100);
    a->say = "+++";
    CHECK(run(3000, [] { return a->hears("OK\r\n"); }));
    CHECK(b->heard == "+++");  // it went down the line, as with a real modem
    a->heard = "";
    a->say = "ATH\r";
    CHECK(run(2000, [] { return a->hears("OK\r\n") && b->hears("NO CARRIER"); }));
    CHECK(!(a->uart.lines & MODEM_DCD) && !(b->uart.lines & MODEM_DCD) && a->link.call < 0 && b->link.call < 0);

    // nobody at that address
    a->heard = "";
    a->say = "ATD*127,0,0,1*1\r";
    CHECK(run(3000, [] { return a->hears("NO ANSWER"); }));

    // a number that is no address calls the peer of the settings; none set: no answer
    a->heard = "";
    a->say = "ATD5551234\r";
    CHECK(run(3000, [] { return a->hears("NO ANSWER"); }));
    snprintf(a->link.peer, sizeof a->link.peer, "localhost:%u", pb);
    a->heard = b->heard = "";
    b->say = "ATS0=1\r";  // b answers by itself at the first ring
    run(200);
    a->say = "ATD5551234\r";
    CHECK(run(3000, [] { return a->hears("CONNECT 28800") && b->hears("RING\r\n\r\nCONNECT 28800"); }));
    a->say = "ping";
    CHECK(run(2000, [] { return b->hears("ping"); }));

    // a's game drops DTR: both sides lose the call
    a->heard = b->heard = "";
    a->uart.mcr = 0;
    CHECK(run(2000, [] { return a->hears("NO CARRIER") && b->hears("NO CARRIER"); }));
    a->uart.mcr = 3;

    // a caller who gives up while b's bell rings: the bell stops, nothing is said
    b->say = "ATS0=0\r";
    run(200);
    b->heard = "";
    other = knock(pb);
    CHECK(run(2000, [] { return b->hears("RING"); }));
    close(other);
    CHECK(run(2000, [] { return b->link.modem.state == Modem::COMMAND; }));
    run(50);  // one more visit takes the ring line down
    CHECK(b->heard == "\r\nRING\r\n" && !(b->uart.lines & MODEM_RI));

    // b calls a: the other direction, after all of the above
    snprintf(line, sizeof line, "ATD*127,0,0,1*%u\r", pa);
    a->heard = b->heard = "";
    b->say = line;
    CHECK(run(3000, [] { return b->hears("CONNECT 28800") && a->hears("RING"); }));
    netlink_end(a->link), netlink_end(b->link);

    printf(failed ? "netlink test: %d of %d FAILED\n" : "netlink test: pass (%2$d checks)\n", failed, checks);
    return failed != 0;
}
#endif
