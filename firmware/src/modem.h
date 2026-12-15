// The modem of the Saturn's NetLink cartridge, as far as a game can tell: Hayes AT commands on a serial port,
// a call that is in fact a TCP connection. No hardware and no network in here: bytes in, bytes out, and five
// things asked of whoever owns it. tools/modem_test.cpp runs it on a computer.
//
// The AT subset and the result codes are the ones NetLink programs are known to use (Yabause's netlink.c is
// the reference for which): E Q V L M W X &x Sn=v I Z H O A D. Behaviour follows a real modem where the two
// differ: echo is per character, "+++" needs a second of silence on each side.
#pragma once
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MODEM_CTS = 1, MODEM_DSR = 2, MODEM_RI = 4, MODEM_DCD = 8 };  // as netuart.v's stat register takes them

struct Modem {
    // What the owner provides.
    void (*to_saturn)(const uint8_t *data, size_t n, void *ctx);  // into the UART, towards the game
    void (*to_peer)(const uint8_t *data, size_t n, void *ctx);    // into the call
    void (*dial)(const char *number, void *ctx);                  // start a call; modem_connected() or modem_dropped() follows
    void (*hang_up)(void *ctx);                                   // end the call, or the attempt
    void (*lines)(uint8_t lines, void *ctx);                      // DCD RI DSR CTS changed
    void *ctx;

    enum { COMMAND, DIALLING, RINGING, DATA, ONLINE_COMMAND } state = COMMAND;
    bool echo = true, quiet = false;
    uint8_t sreg[16] = {0, 0, '+', '\r', '\n', 8, 2, 50};  // S0 rings before answering, S7 seconds to wait for the other side
    char line[80];
    size_t line_n = 0;
    uint8_t out_lines = MODEM_CTS | MODEM_DSR, rings = 0, plus = 0;
    uint32_t last_ms = 0, since_ms = 0, ring_ms = 0;  // last byte from the game, when dialling started, last RING
    bool dtr = false;
};

static void modem_say(Modem &m, const char *text) {
    if (!m.quiet) m.to_saturn((const uint8_t *)text, strlen(text), m.ctx);
}

static void modem_lines(Modem &m, uint8_t set, uint8_t clear) {
    uint8_t now = (m.out_lines | set) & ~clear;
    if (now != m.out_lines) m.lines(m.out_lines = now, m.ctx);
}

static void modem_idle(Modem &m, const char *why) {  // no call any more
    bool had_call = m.state != Modem::COMMAND;
    m.state = Modem::COMMAND;
    m.rings = m.plus = 0;
    modem_lines(m, 0, MODEM_DCD | MODEM_RI);
    if (had_call && why) modem_say(m, why);
}

// One command line, without its "AT" and its end. False: ERROR.
static bool modem_command(Modem &m, const char *p, uint32_t now_ms, bool &answered) {
    for (; *p; p++) {
        char c = toupper((unsigned char)*p);
        if (c == ' ') continue;
        if (c == 'D') {  // the rest of the line is the number
            if (m.state != Modem::COMMAND) return false;
            for (p++; *p == ' ' || toupper((unsigned char)*p) == 'T' || toupper((unsigned char)*p) == 'P'; p++) {}
            m.state = Modem::DIALLING;
            m.since_ms = now_ms;
            m.dial(p, m.ctx);
            return answered = true;  // the result comes with the call
        }
        if (c == 'A') {
            if (m.state != Modem::RINGING) return false;
            modem_lines(m, 0, MODEM_RI);
            m.state = Modem::DATA;
            modem_lines(m, MODEM_DCD, 0);
            modem_say(m, "\r\nCONNECT 28800\r\n");
            return answered = true;
        }
        if (c == 'S') {  // Sn=v, Sn? or just Sn
            char *end;
            unsigned long reg = strtoul(p + 1, &end, 10);
            p = end - 1;
            if (end[0] == '=') {
                unsigned long value = strtoul(end + 1, &end, 10);
                if (reg < sizeof m.sreg) m.sreg[reg] = value;
                p = end - 1;
            } else if (end[0] == '?') {
                char text[16];
                snprintf(text, sizeof text, "\r\n%03u\r\n", reg < sizeof m.sreg ? m.sreg[reg] : 0);
                modem_say(m, text);
                p = end;
            }
            continue;
        }
        if (c == '&' || c == '\\' || c == '%') {  // &C1 \N3 %C0...: taken, nothing to do
            if (p[1]) p++;
            c = 0;
        }
        int n = isdigit((unsigned char)p[1]) ? *++p - '0' : 0;
        while (isdigit((unsigned char)p[1])) p++;
        switch (c) {
            case 'E': m.echo = n; break;
            case 'Q': m.quiet = n; break;
            case 'I': if (n == 0) modem_say(m, "\r\n28800\r\n"); break;
            case 'Z':
                m.echo = true, m.quiet = false;
                [[fallthrough]];  // and hang up
            case 'H':
                if (m.state != Modem::COMMAND) m.hang_up(m.ctx);
                modem_idle(m, nullptr);
                break;
            case 'O':
                if (m.state != Modem::ONLINE_COMMAND) return false;
                m.state = Modem::DATA;
                modem_say(m, "\r\nCONNECT 28800\r\n");
                return answered = true;
            default: break;  // L M V W X and what is not known: as a modem that has no use for it
        }
    }
    return true;
}

// Bytes the game wrote to the UART.
static void modem_from_saturn(Modem &m, const uint8_t *data, size_t n, uint32_t now_ms) {
    for (size_t i = 0; i < n; i++) {
        uint8_t c = data[i];
        if (m.state == Modem::DATA) {
            // "+++" after a second of silence (and before another, see modem_tick) is not data's business, but a
            // real modem has sent it by the time it knows: so do we. Nothing here leaves DATA, so the rest of the
            // visit goes out in one piece: one TCP segment, not one per byte (Kronos's and Yabause's netlink.c
            // mix up their receive buffer when bytes come one at a time: tools/emu_netlink_test.sh).
            for (size_t j = i; j < n; j++) {
                m.plus = data[j] == m.sreg[2] && (m.plus || now_ms - m.last_ms >= 1000) ? m.plus + 1 : 0;
                m.last_ms = now_ms;
            }
            m.to_peer(data + i, n - i, m.ctx);
            return;
        }
        m.last_ms = now_ms;
        if (m.state == Modem::DIALLING) {  // any key while dialling gives up
            m.hang_up(m.ctx);
            modem_idle(m, "\r\nNO CARRIER\r\n");
            continue;
        }
        if (m.echo) m.to_saturn(&c, 1, m.ctx);
        if (c == m.sreg[5]) {
            if (m.line_n) m.line_n--;
        } else if (c != m.sreg[3]) {
            // A line starts at its "AT": what comes before is none of it. A game whose server hung up went on sending
            // it packets (Coup's keepalive, no end of line in them), and the "AT" of its next call, behind those, was
            // no command: no OK, no call (console, 15/12/2026).
            bool a = toupper(c) == 'A';
            if (m.line_n == 0 && !a) continue;
            if (m.line_n == 1 && toupper(c) != 'T') {
                m.line_n = a;
                continue;
            }
            if (m.line_n < sizeof m.line - 1) m.line[m.line_n++] = c;
        } else {
            m.line[m.line_n] = 0;
            m.line_n = 0;
            if (toupper((unsigned char)m.line[0]) != 'A' || toupper((unsigned char)m.line[1]) != 'T') continue;  // noise, an empty line
            bool answered = false;
            if (!modem_command(m, m.line + 2, now_ms, answered)) modem_say(m, "\r\nERROR\r\n");
            else if (!answered) modem_say(m, "\r\nOK\r\n");
        }
    }
}

// Bytes that came through the call.
static void modem_from_peer(Modem &m, const uint8_t *data, size_t n) {
    if (m.state == Modem::DATA) m.to_saturn(data, n, m.ctx);  // in online command mode a real modem drops them too
}

// The call we dialled is up.
static void modem_connected(Modem &m) {
    if (m.state != Modem::DIALLING) return;
    m.state = Modem::DATA;
    modem_lines(m, MODEM_DCD, 0);
    modem_say(m, "\r\nCONNECT 28800\r\n");
}

// The call ended or never happened.
static void modem_dropped(Modem &m) {
    // A caller who gave up before we answered: the bell just stops.
    if (m.state != Modem::COMMAND) modem_idle(m, m.state == Modem::DIALLING ? "\r\nNO ANSWER\r\n" : m.state == Modem::RINGING ? nullptr : "\r\nNO CARRIER\r\n");
}

// Someone is calling. False: busy, the owner should refuse.
static bool modem_incoming(Modem &m, uint32_t now_ms) {
    if (m.state != Modem::COMMAND) return false;
    m.state = Modem::RINGING;
    m.rings = 0;
    m.ring_ms = now_ms - 6000;  // the first RING at the next tick
    return true;
}

// DTR as the game drives it (MCR bit 0). Dropping it during a call hangs up, as &D2.
static void modem_dtr(Modem &m, bool dtr) {
    if (m.dtr && !dtr && m.state != Modem::COMMAND) {
        m.hang_up(m.ctx);
        modem_idle(m, "\r\nNO CARRIER\r\n");
    }
    m.dtr = dtr;
}

// Time: call a few times a second.
static void modem_tick(Modem &m, uint32_t now_ms) {
    if (m.state == Modem::DATA && m.plus == 3 && now_ms - m.last_ms >= 1000) {
        m.plus = 0;
        m.state = Modem::ONLINE_COMMAND;
        modem_say(m, "\r\nOK\r\n");
    } else if (m.state == Modem::DIALLING && now_ms - m.since_ms >= m.sreg[7] * 1000u) {
        m.hang_up(m.ctx);
        modem_idle(m, "\r\nNO ANSWER\r\n");
    } else if (m.state == Modem::RINGING) {
        if (now_ms - m.ring_ms >= 2000) modem_lines(m, 0, MODEM_RI);  // two seconds of bell, four of silence
        if (now_ms - m.ring_ms >= 6000) {
            m.ring_ms = now_ms;
            modem_lines(m, MODEM_RI, 0);
            modem_say(m, "\r\nRING\r\n");
            if (m.sreg[0] && ++m.rings >= m.sreg[0]) {
                bool answered;
                modem_command(m, "A", now_ms, answered);
            }
        }
    }
}

// Where a dialled number leads. Yabause's and Kronos's convention is understood, so a Saturn can call an emulator
// and the other way round: "...*192,168,1,10*1337" (commas for dots, the port optional). Any other number is
// looked up by the owner (its phone book). False: not of that form.
static bool modem_number_address(const char *number, char *host, size_t host_size, uint16_t &port) {
    const char *star = strchr(number, '*');
    if (!star) return false;
    size_t n = 0;
    for (star++; *star && *star != '*' && n + 1 < host_size; star++) host[n++] = *star == ',' ? '.' : *star;
    host[n] = 0;
    port = *star == '*' ? atoi(star + 1) : 1337;
    return n > 0 && port;
}
