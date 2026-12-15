// The software NetLink on a computer, end to end minus the cable: a "game" drives the 16550 the way a homebrew
// serial driver does (firmware/src/softuart.h's two register functions, the same ones compiled into the game),
// the Link visits the same block of memory (soft_visit) and calls a game server of the telephone book, which is
// a socket here: the tunnel's AUTH first, then bytes both ways.
//   c++ -std=c++17 -Wall -o tools/ra/build/softuart_test tools/softuart_test.cpp && tools/ra/build/softuart_test
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>

#include <arpa/inet.h>

#include "../firmware/src/netlink.h"
#include "../firmware/src/softuart.h"

static int checks;
#define CHECK(what) \
    do { \
        checks++; \
        if (!(what)) return printf("FAILED at line %d: %s\n", __LINE__, #what), 1; \
    } while (0)

static uint8_t block[SOFT_END];  // the SDRAM both sides see
static NetLink phone;
// The SAROO's FPGA, as softuart.h tells it: what the Saturn writes, read wrong by the Link now and then (never twice
// running: a look gone wrong is put right by the next fetch). Harsher than the real thing, which is one word.
static bool glitches;
static SoftUart uart = {[](uint32_t at, uint8_t *dst, uint32_t n) {
                            static unsigned looks;
                            memcpy(dst, block + at, n);
                            if (glitches && ++looks % 3 == 0)
                                for (uint32_t i = SOFT_TX_HEAD; i < at + n; i++)
                                    if (i >= at && rand() % 8 == 0) dst[i - at] ^= 1 + rand() % 255;
                            return true;
                        },
                        [](uint32_t at, const uint8_t *src, uint32_t n) { return memcpy(block + at, src, n), true; }};
static char book[256];

static uint32_t now() {
    static const auto start = std::chrono::steady_clock::now();
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
}

// The game's server: says nothing before the tunnel's hello, a greeting right after it, then an echo.
static int door = -1, guest = -1;
static std::string heard;
static bool greeted, gone, refuse;
static void server() {
    if (guest < 0) {
        guest = accept(door, nullptr, nullptr);
        if (guest >= 0) fcntl(guest, F_SETFL, O_NONBLOCK), heard.clear(), greeted = gone = false;
        return;
    }
    char data[512];
    ssize_t got = recv(guest, data, sizeof data, 0);
    if (got == 0 || (got < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) close(guest), guest = -1, gone = true;  // closed, or reset
    if (got <= 0) return;
    if (greeted) return (void)send(guest, data, got, 0);
    heard.append(data, got);
    if (heard.size() >= 5 && heard.size() == 5u + (uint8_t)heard[4]) greeted = true, send(guest, refuse ? "\0" : "\1HELLO", refuse ? 1 : 6, 0);
}

static void pump() {
    netlink_step(phone, now());
    server();
}

// The game's side, as a polling driver has it.
static void put(const std::string &text) {
    for (char c : text) {
        while (!(soft_reg_read(block, 5) & 0x20)) pump();
        soft_reg_write(block, 0, c);
    }
}
static std::string got;
static bool expect(const char *text, uint32_t ms = 3000) {  // everything read until text shows; got keeps it
    got.clear();
    for (uint32_t start = now(); now() - start < ms;) {
        while (soft_reg_read(block, 5) & 1) got += (char)soft_reg_read(block, 0);
        if (got.find(text) != std::string::npos) return true;
        pump();
    }
    return false;
}

int main() {
    alarm(20);  // a driver waiting for a byte that never comes must not wait for ever
    // The book, as the tunnel writes it.
    struct sockaddr_in at = {};
    socklen_t size = sizeof at;
    at.sin_family = AF_INET;
    at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    door = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(!bind(door, (struct sockaddr *)&at, sizeof at) && !listen(door, 1) && !getsockname(door, (struct sockaddr *)&at, &size));
    fcntl(door, F_SETFL, O_NONBLOCK);
    snprintf(book, sizeof book,
             "; Each [server:1994XX] section maps a dial code\n[server:199401]\nname = Coup\nhost = 127.0.0.1\r\nport = %u\n"
             "shared_secret = Sat#urn 2025!Key  \nauth_magic = AUTH\n\n[server:199407]\nname = Ghost\nhost = ghost.example\nport = 4827\nhandler = transparent\n",
             ntohs(at.sin_port));
    char host[64], secret[64];
    uint16_t port;
    CHECK(netlink_book_find(book, "199407", host, sizeof host, port, secret, sizeof secret) && !strcmp(host, "ghost.example") && port == 4827 && !secret[0]);
    CHECK(netlink_book_find(book, "199401", host, sizeof host, port, secret, sizeof secret) && !strcmp(host, "127.0.0.1") && !strcmp(secret, "Sat#urn 2025!Key"));
    CHECK(!netlink_book_find(book, "1994", host, sizeof host, port, secret, sizeof secret) && !netlink_book_find(book, "", host, sizeof host, port, secret, sizeof secret));

    phone.visit = [](uint8_t lines, const uint8_t *out, size_t n, size_t &taken, uint8_t &mcr, uint8_t *in, size_t &in_n, void *) {
        return soft_visit(uart, lines, out, n, taken, mcr, in, in_n);
    };
    phone.book = [](const char *number, char *host, size_t host_size, uint16_t &port, char *secret, size_t secret_size) {
        return netlink_book_find(book, number, host, host_size, port, secret, secret_size);
    };
    phone.port = 0;  // any: nobody calls us here
    netlink_begin(phone);

    // No Link yet: no modem. One visit lays the block out.
    memset(block, 0xEE, sizeof block);
    CHECK(!soft_there(block));
    pump();
    CHECK(soft_there(block));

    // The driver's detection and its start.
    CHECK(soft_reg_read(block, 5) == 0x60);
    soft_reg_write(block, 7, 0xA5);
    CHECK(soft_reg_read(block, 7) == 0xA5);
    soft_reg_write(block, 1, 0);
    soft_reg_write(block, 3, 0x83);  // the divisor latch: what is written to 0 is not a byte to send
    soft_reg_write(block, 0, 12);
    soft_reg_write(block, 1, 0);
    CHECK(soft_reg_read(block, 0) == 0);
    soft_reg_write(block, 3, 0x03);
    soft_reg_write(block, 2, 0x07);
    soft_reg_write(block, 4, 0x0B);
    CHECK(soft_reg_read(block, 2) == 0xC1 && soft_reg_read(block, 3) == 0x03 && soft_reg_read(block, 4) == 0x0B);
    CHECK(soft_reg_read(block, 6) == 0x30);  // CTS DSR, nothing new (the block came with them)
    pump();
    CHECK(phone.modem.dtr && phone.modem.line_n == 0);
    glitches = true;  // from here on: not a byte more or less, and DTR never seen down (the call would be hung up)

    // The modem's words.
    put("AT\r");
    CHECK(expect("OK\r\n"));
    put("ATZ\r");
    CHECK(expect("OK\r\n"));
    put("ATE0\r");
    CHECK(expect("OK\r\n"));
    put("ATX3\r");
    CHECK(expect("OK\r\n") && got.find("ATX3") == std::string::npos);
    put("ATV1\r");
    CHECK(expect("OK\r\n"));

    // A number nobody has, and no peer in the settings.
    put("ATDT5551234\r");
    CHECK(expect("NO ANSWER\r\n"));

    // The game's server.
    put("ATDT199401\r");
    CHECK(expect("CONNECT"));
    CHECK(heard == std::string("AUTH\x10Sat#urn 2025!Key"));
    CHECK(soft_reg_read(block, 6) == 0xB8 && soft_reg_read(block, 6) == 0xB0);  // DCD, new once
    for (uint32_t start = now(); now() - start < 100;) pump();  // the game draws a frame or two
    soft_reg_write(block, 2, 0x03);                             // and drops the rest of the CONNECT line
    CHECK(!(soft_reg_read(block, 5) & 1));
    CHECK(expect("HELLO") && got == "HELLO");  // the server's first words waited for that

    // More than a ring of bytes each way, in pieces as a game sends them.
    std::string sent, back;
    for (int i = 0; i < 1500; i++) sent += (char)(i * 7 + i / 256);
    for (size_t i = 0; i < sent.size(); i += 100) {  // and the game does not read meanwhile: the echo waits its turn
        put(sent.substr(i, 100));
        for (uint32_t start = now(); now() - start < 10;) pump();
    }
    for (uint32_t start = now(); back.size() < sent.size() && now() - start < 3000;) expect("\xff\xfe never", 20), back += got;
    CHECK(back == sent);

    // The SAROO starts again in the middle (its memory is not what we left): a new block, the call over.
    memset(block, 0, sizeof block);
    for (uint32_t start = now(); !gone && now() - start < 1000;) pump();
    CHECK(soft_there(block) && gone && phone.modem.state == Modem::COMMAND);
    expect("never", 50);  // NO CARRIER, to a game that is no longer there
    soft_reg_write(block, 4, 0x0B);
    put("AT\r");
    CHECK(expect("OK\r\n"));

    // A server that says no.
    refuse = true;
    put("ATDT199401\r");
    CHECK(expect("NO ANSWER\r\n") && phone.call < 0 && greeted);

    printf("ok: %d checks\n", checks);
    return 0;
}
