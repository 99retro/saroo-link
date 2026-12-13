// The ESP32 firmware's SAROO protocol (firmware/src/monitor_proto.h), run on a computer against a real SAROO
// on a serial port. Same code the ESP32 runs; only get()/put() and the String class are stand-ins.
//   c++ -std=c++17 -o tools/ra/build/proto_test tools/proto_test.cpp && tools/ra/build/proto_test /dev/cu.usbmodem1101
// SAROO out of the Saturn expected: the snapshot check wants the agent NOT to answer.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <string>
#include <termios.h>
#include <unistd.h>

struct String : std::string {  // the little of Arduino's String the protocol uses
    using std::string::string;
    String(const char *p, size_t n) : std::string(p, n) {}
    String(const std::string &s) : std::string(s) {}
    bool startsWith(const char *p) const { return rfind(p, 0) == 0; }
    int indexOf(const char *p) const { return (int)find(p); }
};
static String operator+(const String &a, const char *b) { return String((const std::string &)a + b); }
static String operator+(const char *a, const String &b) { return String(a + (const std::string &)b); }

static int fd;

static bool get(uint8_t *dst, uint32_t n, uint32_t ms) {
    for (uint8_t scratch; n;) {
        pollfd p = {fd, POLLIN, 0};
        if (poll(&p, 1, ms) <= 0 || read(fd, dst ? dst : &scratch, 1) != 1) return false;
        if (dst) dst++;
        n--;
    }
    return true;
}

static bool put(const uint8_t *src, uint32_t n) { return write(fd, src, n) == (ssize_t)n; }

#include "../firmware/src/monitor_proto.h"
#include "../firmware/src/games.h"

static int failed;
static void check(bool ok, const char *what) { printf("%s  %s\n", ok ? "ok  " : "FAIL", what), failed += !ok; }
#define CHECK(what) check(what, #what)

static uint32_t sunk;
static bool sink(const uint8_t *, uint32_t n, void *) { return sunk += n, true; }

int main(int argc, char **argv) {
    fd = open(argc > 1 ? argv[1] : "/dev/cu.usbmodem1101", O_RDWR | O_NOCTTY);
    if (fd < 0) return perror("port"), 2;
    termios t;
    tcgetattr(fd, &t);
    cfmakeraw(&t);
    tcsetattr(fd, TCSANOW, &t);
    until(PROMPT, nullptr, 500);  // the greeting, when there is one

    if (argc > 2 && !strcmp(argv[2], "games")) {  // "<md5 of the header as hex> <folder>" per game: compare with tools/saroo.py ra
        String listing, name;
        bool dir;
        uint8_t header[512];
        if (!cart_cmd("", nullptr, 1500) || !cart_cmd(String("ls ") + GAMES_DIR, &listing, 3000)) return 1;
        for (const char *at = listing.c_str(); ls_next(at, dir, name);) {
            if (!dir) continue;
            bool ok = game_header(String(GAMES_DIR) + "/" + name, header);
            unsigned sum = 0;
            for (int i = 0; ok && i < 512; i++) sum = sum * 31 + header[i];
            printf("%s %.10s %08x %s\n", ok ? "disc" : "none", ok ? (const char *)header + 0x20 : "", ok ? sum : 0, name.c_str());
        }
        return 0;
    }

    String info;
    uint8_t id[4], pattern[300], back[300], snap[16];
    uint32_t bytes = 0;
    for (int i = 0; i < 300; i++) pattern[i] = i * 7 + 1;
    CHECK(cart_cmd("", nullptr, 1500));
    CHECK(cart_cmd("info", &info, 3000) && info.indexOf("link  :") >= 0);
    CHECK(cart_read(0x60000000, id, 4) && id[0] == 0x53 && id[1] == 0x52);   // FPGA id "SR"
    CHECK(cart_write(0x61F03000, pattern, sizeof pattern));                  // free SDRAM beside the agent
    CHECK(cart_read(0x61F03000, back, sizeof back) && !memcmp(back, pattern, sizeof back));
    CHECK(!cart_snap(snap, sizeof snap, 50));                                // no Saturn: no answer, request withdrawn
    CHECK(cart_read(0x61F00404, back, 8) && !memcmp(back, back + 4, 4));     // REQ == DONE again
    sunk = 0;
    CHECK(cart_file("/SAROO/saroocfg.txt", sink, nullptr, bytes) && bytes > 100 && sunk == bytes);
    CHECK(!cart_file("/SAROO/no-such-file", sink, nullptr, bytes));          // "err 4", stream must stay in step
    CHECK(cart_fread("/SAROO/saroocfg.txt", 4, back, 8) && cart_fread("/SAROO/saroocfg.txt", 0, back + 8, 12) && !memcmp(back, back + 12, 8));
    CHECK(!cart_fread("/SAROO/no-such-file", 0, back, 8) && cart_cmd("", nullptr, 1500));
    CHECK(cart_cmd("tv SAROO Link  proto_test", &info, 3000));
    CHECK(cart_read(0x61009500, back, 10) && !memcmp(back, "SAROO Link", 10));
    info = "";
    CHECK(cart_cmd("info", &info, 3000) && info.indexOf("agent :") >= 0);    // still in step after all of it
    printf(failed ? "%d FAILED\n" : "protocol test: pass\n", failed);
    return failed != 0;
}
