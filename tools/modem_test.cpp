// firmware/src/modem.h on a computer: a scripted game on one side, a scripted call on the other.
//   c++ -std=c++17 -Wall -o tools/ra/build/modem_test tools/modem_test.cpp && tools/ra/build/modem_test
#include <string>

#include "../firmware/src/modem.h"

static std::string saturn, peer, dialled;
static int hung, last_lines = -1;
static int failed, checks;

static void check(bool ok, const char *what) {
    checks++;
    if (!ok) printf("FAIL  %s\n      saturn=[%s] peer=[%s]\n", what, saturn.c_str(), peer.c_str()), failed++;
}
#define CHECK(what) check(what, #what)

static Modem fresh() {
    Modem m;
    m.to_saturn = [](const uint8_t *d, size_t n, void *) { saturn.append((const char *)d, n); };
    m.to_peer = [](const uint8_t *d, size_t n, void *) { peer.append((const char *)d, n); };
    m.dial = [](const char *number, void *) { dialled = number; };
    m.hang_up = [](void *) { hung++; };
    m.lines = [](uint8_t lines, void *) { last_lines = lines; };
    saturn = peer = dialled = "";
    hung = 0;
    last_lines = -1;
    return m;
}

static std::string game(Modem &m, const char *text, uint32_t now) {  // what the game gets back for what it sends
    saturn = "";
    modem_from_saturn(m, (const uint8_t *)text, strlen(text), now);
    return saturn;
}

int main() {
    Modem m = fresh();
    // commands: echoed a character at a time, answered OK; echo off; several on a line; S registers; nonsense
    CHECK(game(m, "AT\r", 0) == "AT\r\r\nOK\r\n");
    CHECK(game(m, "ATE0\r", 0) == "ATE0\r\r\nOK\r\n");
    CHECK(game(m, "AT\r", 0) == "\r\nOK\r\n");
    CHECK(game(m, "at&f e0 v1 &c1&d2 s0=0 s7=30 x4\r", 0) == "\r\nOK\r\n" && m.sreg[7] == 30 && m.sreg[0] == 0);
    CHECK(game(m, "ATS7?\r", 0) == "\r\n030\r\n\r\nOK\r\n");
    CHECK(game(m, "ATI0\r", 0) == "\r\n28800\r\n\r\nOK\r\n");
    CHECK(game(m, "hello\r", 0) == "" && game(m, "\r", 0) == "");
    CHECK(game(m, "\1\4\2\1\4a AT\r", 0) == "\r\nOK\r\n" && game(m, "xATI0\r", 0) == "\r\n28800\r\n\r\nOK\r\n");  // what is before the AT
    CHECK(game(m, "ATX\b\bT\r", 0) == "\r\nOK\r\n");   // backspace edits the line
    CHECK(game(m, "ATO\r", 0) == "\r\nERROR\r\n");     // no call to go back to
    CHECK(game(m, "ATA\r", 0) == "\r\nERROR\r\n");     // nobody is calling

    // a call out: number handed over, nothing said until it is up, then carrier and data both ways
    CHECK(game(m, "ATDT 555-1234\r", 1000) == "" && dialled == "555-1234" && m.state == Modem::DIALLING);
    modem_connected(m);
    CHECK(saturn == "\r\nCONNECT 28800\r\n" && (last_lines & MODEM_DCD) && m.state == Modem::DATA);
    CHECK(game(m, "AT\rhello", 2000) == "" && peer == "AT\rhello");   // in a call, commands are data
    saturn = "";
    modem_from_peer(m, (const uint8_t *)"world", 5);
    CHECK(saturn == "world");

    // "+++": only with silence before and after
    peer = "";
    CHECK(game(m, "+++", 2100) == "");   // too soon after "hello"
    modem_tick(m, 4000);
    CHECK(m.state == Modem::DATA);
    game(m, "+++", 5200);
    modem_tick(m, 5700);
    CHECK(m.state == Modem::DATA);       // not a second of silence yet
    saturn = "";
    modem_tick(m, 6300);
    CHECK(m.state == Modem::ONLINE_COMMAND && saturn == "\r\nOK\r\n" && peer == "++++++");
    CHECK(game(m, "ATO\r", 7000) == "\r\nCONNECT 28800\r\n" && m.state == Modem::DATA);
    game(m, "+++", 9000);
    game(m, "x", 9100);                  // followed by data: not an escape
    modem_tick(m, 11000);
    CHECK(m.state == Modem::DATA);
    game(m, "+++", 13000);
    modem_tick(m, 14100);
    CHECK(game(m, "ATH\r", 15000) == "\r\nOK\r\n" && hung == 1 && !(last_lines & MODEM_DCD) && m.state == Modem::COMMAND);

    // the other side hangs up; a call nobody answers; a key while dialling
    game(m, "ATD1\r", 20000);
    modem_connected(m);
    saturn = "";
    modem_dropped(m);
    CHECK(saturn == "\r\nNO CARRIER\r\n" && !(last_lines & MODEM_DCD) && m.state == Modem::COMMAND);
    game(m, "ATS7=5\r", 21000);
    game(m, "ATD2\r", 22000);
    saturn = "";
    modem_tick(m, 26000);
    CHECK(saturn == "" && m.state == Modem::DIALLING);
    modem_tick(m, 27100);
    CHECK(saturn == "\r\nNO ANSWER\r\n" && hung == 2 && m.state == Modem::COMMAND);
    game(m, "ATD3\r", 30000);
    CHECK(game(m, "x", 30500) == "\r\nNO CARRIER\r\n" && hung == 3);
    game(m, "ATD4\r", 31000);
    saturn = "";
    modem_dropped(m);
    CHECK(saturn == "\r\nNO ANSWER\r\n");

    // a call in: RING with the ring line, answered by hand; busy while in a call
    CHECK(modem_incoming(m, 40000));
    saturn = "";
    modem_tick(m, 40100);
    CHECK(saturn == "\r\nRING\r\n" && (last_lines & MODEM_RI));
    modem_tick(m, 42200);
    CHECK(!(last_lines & MODEM_RI));
    saturn = "";
    modem_tick(m, 46200);
    CHECK(saturn == "\r\nRING\r\n");
    CHECK(game(m, "ATA\r", 47000) == "\r\nCONNECT 28800\r\n" && (last_lines & MODEM_DCD) && !(last_lines & MODEM_RI));
    CHECK(!modem_incoming(m, 48000));
    // DTR dropped by the game ends the call
    modem_dtr(m, true);
    saturn = "";
    modem_dtr(m, false);
    CHECK(saturn == "\r\nNO CARRIER\r\n" && hung == 4 && m.state == Modem::COMMAND);
    // answered by itself after S0 rings
    game(m, "ATS0=2\r", 50000);
    modem_incoming(m, 50000);
    modem_tick(m, 50100);
    CHECK(m.state == Modem::RINGING);
    saturn = "";
    modem_tick(m, 56200);
    CHECK(m.state == Modem::DATA && saturn == "\r\nRING\r\n\r\nCONNECT 28800\r\n");
    // quiet mode says nothing; reset brings words back and hangs up
    CHECK(game(m, "x", 60000) == "");
    game(m, "+++", 62000);
    modem_tick(m, 63100);
    CHECK(game(m, "ATQ1\r", 64000) == "" && game(m, "AT\r", 64000) == "");
    CHECK(game(m, "ATZ\r", 65000) == "\r\nOK\r\n" && hung == 5 && m.echo);

    // numbers that are addresses, as Yabause and Kronos dial them
    char host[40];
    uint16_t port = 0;
    CHECK(modem_number_address("1234*192,168,1,10*4000", host, sizeof host, port) && !strcmp(host, "192.168.1.10") && port == 4000);
    CHECK(modem_number_address("*10,0,0,2", host, sizeof host, port) && !strcmp(host, "10.0.0.2") && port == 1337);
    CHECK(!modem_number_address("18007798852", host, sizeof host, port));

    printf(failed ? "modem test: %d of %d FAILED\n" : "modem test: pass (%2$d checks)\n", failed, checks);
    return failed != 0;
}
