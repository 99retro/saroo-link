// The NetLink's telephone line: the modem (modem.h) between the UART in the SAROO's FPGA and a TCP connection.
// A call out is a connection to another Link, or to an emulator (Yabause and Kronos speak the same raw bytes);
// a call in is a connection to our port. Plain BSD sockets, so tools/netlink_test.cpp runs two of these against
// each other on a computer.
//
// As in the emulators, the caller hears CONNECT when the TCP connection is up, which is before the other side
// has answered its RING: what it sends until then is lost, as on a line that is still ringing.
//
// A number of the telephone book calls a game's server instead (homebrew: each game dials its own code). The
// book and what a server wants to hear are the community tunnel's (eaudunord/Netlink, tunnel/netlink_config.ini
// and netlink.py's bridge): "AUTH", a length, the book's word for that server; one byte 1 back, and from there
// the bytes as they are.
#pragma once
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#include "modem.h"

struct NetLink {
    // One visit to the UART (monitor_proto.h: cart_net). False: not now (the SAROO is busy or away).
    bool (*visit)(uint8_t lines, const uint8_t *out, size_t n, size_t &taken, uint8_t &mcr, uint8_t *in, size_t &in_n, void *ctx);
    void *ctx;
    // Where a number of the telephone book leads, and its server's word ("" when it wants none). False: not there.
    bool (*book)(const char *number, char *host, size_t host_size, uint16_t &port, char *secret, size_t secret_size) = nullptr;
    char peer[64] = "";    // who a number that says nothing by itself calls: "host" or "host:port"
    uint16_t port = 1337;  // where we answer

    Modem modem;
    int listener = -1, call = -1;
    bool connecting = false, failed = false;
    char secret[64] = "";            // of the server being called
    bool auth = false;               // said, its answer awaited
    uint32_t up_ms = 0, hold_ms = 0; // a server's first words wait for the game to be listening
    uint8_t lines = MODEM_CTS | MODEM_DSR;
    uint8_t queue[2048];  // towards the Saturn
    size_t queued = 0;
};

static void netlink_close(NetLink &n) {
    if (n.call >= 0) close(n.call);
    n.call = -1;
    n.connecting = n.auth = false;
}

// One number of the tunnel's book: "[server:199401]", then "host = ", "port = " and, for most, "shared_secret = ".
static inline bool netlink_book_find(const char *ini, const char *number, char *host, size_t host_size, uint16_t &port, char *secret, size_t secret_size) {
    char head[40], key[24], value[80];
    snprintf(head, sizeof head, "[server:%s]", number);
    const char *p = strstr(ini, head);
    if (!p) return false;
    host[0] = secret[0] = 0, port = 0;
    for (p = strchr(p, '\n'); p && *++p != '['; p = strchr(p, '\n')) {
        if (sscanf(p, " %23[a-z_] = %79[^\r\n]", key, value) != 2) continue;
        for (size_t k = strlen(value); k && value[k - 1] == ' ';) value[--k] = 0;
        if (!strcmp(key, "host")) snprintf(host, host_size, "%s", value);
        if (!strcmp(key, "port")) port = atoi(value);
        if (!strcmp(key, "shared_secret")) snprintf(secret, secret_size, "%s", value);
    }
    return host[0] && port;
}

static void netlink_socket_options(int s) {
    int on = 1;
    fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);  // a game's packets are a few bytes and want to go now
}

// "...*192,168,1,10*1337" says where by itself; a number of the book calls its server; anything else the peer of
// the settings.
static void netlink_dial(const char *number, void *ctx) {
    NetLink &n = *(NetLink *)ctx;
    char host[64], port_text[8];
    uint16_t port = 1337;
    n.secret[0] = 0;
    n.hold_ms = 0;
    if (!modem_number_address(number, host, sizeof host, port) && !(n.book && n.book(number, host, sizeof host, port, n.secret, sizeof n.secret))) {
        n.secret[0] = 0;
        port = 1337;
        snprintf(host, sizeof host, "%s", n.peer);
        if (char *colon = strrchr(host, ':')) {
            port = atoi(colon + 1);
            *colon = 0;
        }
    }
    snprintf(port_text, sizeof port_text, "%u", port);
    netlink_close(n);
    n.failed = true;  // until a connection is under way
    struct addrinfo hints = {}, *found = nullptr;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (!host[0] || getaddrinfo(host, port_text, &hints, &found) || !found) return;  // ponytail: a name lookup blocks the line for its duration
    n.call = socket(AF_INET, SOCK_STREAM, 0);
    if (n.call >= 0) {
        netlink_socket_options(n.call);
        if (!connect(n.call, found->ai_addr, found->ai_addrlen) || errno == EINPROGRESS) n.connecting = true, n.failed = false;
        else netlink_close(n);
    }
    freeaddrinfo(found);
}

static void netlink_begin(NetLink &n) {
    n.modem.ctx = &n;
    n.modem.dial = netlink_dial;
    n.modem.hang_up = [](void *ctx) { netlink_close(*(NetLink *)ctx); };
    n.modem.lines = [](uint8_t lines, void *ctx) { ((NetLink *)ctx)->lines = lines; };
    n.modem.to_saturn = [](const uint8_t *data, size_t count, void *ctx) {
        NetLink &n = *(NetLink *)ctx;
        if (count > sizeof n.queue - n.queued) count = sizeof n.queue - n.queued;  // the call is only read when there is room; the modem's own words are short
        memcpy(n.queue + n.queued, data, count);
        n.queued += count;
    };
    n.modem.to_peer = [](const uint8_t *data, size_t count, void *ctx) {
        NetLink &n = *(NetLink *)ctx;
        // ponytail: no queue this way. A game sends 3 kB/s at most and the socket holds seconds of that; a peer
        // that stopped reading for so long is a dead call.
        if (n.call >= 0 && !n.connecting && send(n.call, data, count, 0) != (ssize_t)count) n.failed = true;
    };
}

static void netlink_listen(NetLink &n) {
    int on = 1;
    struct sockaddr_in any = {};
    any.sin_family = AF_INET;
    any.sin_port = htons(n.port);
    n.listener = socket(AF_INET, SOCK_STREAM, 0);
    if (n.listener < 0) return;
    setsockopt(n.listener, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
    fcntl(n.listener, F_SETFL, fcntl(n.listener, F_GETFL, 0) | O_NONBLOCK);
    if (bind(n.listener, (struct sockaddr *)&any, sizeof any) || listen(n.listener, 1)) close(n.listener), n.listener = -1;
}

static void netlink_end(NetLink &n) {  // the port given back, the call dropped, the game told
    netlink_close(n);
    modem_dropped(n.modem);
    if (n.listener >= 0) close(n.listener);
    n.listener = -1;
}

// Call as often as the line should be quick: every few ms. True when bytes moved (call again at once).
static bool netlink_step(NetLink &n, uint32_t now_ms) {
    bool moved = false;
    modem_tick(n.modem, now_ms);

    uint8_t in[255], mcr = 0;
    size_t in_n = 0, taken = 0;
    if (n.visit(n.lines, n.queue, n.queued < 255 ? n.queued : 255, taken, mcr, in, in_n, n.ctx)) {
        memmove(n.queue, n.queue + taken, n.queued -= taken);
        modem_dtr(n.modem, mcr & 1);
        modem_from_saturn(n.modem, in, in_n, now_ms);
        moved = taken || in_n;
    }

    if (n.listener < 0) netlink_listen(n);
    int caller = n.listener < 0 ? -1 : accept(n.listener, nullptr, nullptr);
    if (caller >= 0) {
        if (n.call >= 0 || !modem_incoming(n.modem, now_ms)) close(caller);  // engaged
        else netlink_socket_options(n.call = caller);
    }

    if (n.call >= 0 && n.connecting) {
        fd_set writable;
        struct timeval none = {};
        FD_ZERO(&writable);
        FD_SET(n.call, &writable);
        if (select(n.call + 1, nullptr, &writable, nullptr, &none) > 0) {
            int error = 0;
            socklen_t size = sizeof error;
            getsockopt(n.call, SOL_SOCKET, SO_ERROR, &error, &size);
            n.connecting = false;
            if (error) n.failed = true;
            else if (!n.secret[0]) modem_connected(n.modem);
            else {
                uint8_t hello[5 + sizeof n.secret] = {'A', 'U', 'T', 'H', (uint8_t)strlen(n.secret)};
                memcpy(hello + 5, n.secret, hello[4]);
                n.auth = send(n.call, hello, 5 + hello[4], 0) == 5 + hello[4];
                n.failed = !n.auth;
            }
        }
    } else if (n.call >= 0 && n.auth) {
        uint8_t yes;
        ssize_t got = recv(n.call, &yes, 1, 0);
        if (got == 1 && yes == 1) {
            // The game throws away what it has received as soon as it reads CONNECT (the modems' noise, on a real
            // line, where the tunnel only calls the server after it): the server's first words wait for that.
            n.auth = false, n.up_ms = now_ms, n.hold_ms = 500;
            modem_connected(n.modem);
        } else if (got >= 0 || (errno != EAGAIN && errno != EWOULDBLOCK)) n.failed = true;
    } else if (n.call >= 0 && n.queued < sizeof n.queue && now_ms - n.up_ms >= n.hold_ms) {
        uint8_t data[256];
        size_t room = sizeof n.queue - n.queued;
        ssize_t got = recv(n.call, data, room < sizeof data ? room : sizeof data, 0);
        if (got > 0) modem_from_peer(n.modem, data, got), moved = true;
        else if (got == 0 || (errno != EAGAIN && errno != EWOULDBLOCK)) n.failed = true;
    }
    if (n.failed) {
        n.failed = false;
        netlink_close(n);
        modem_dropped(n.modem);
    }
    return moved;
}

static const char *netlink_state(const NetLink &n) {
    switch (n.modem.state) {
        case Modem::DIALLING: return "dialling";
        case Modem::RINGING: return "ringing";
        case Modem::COMMAND: return "idle";
        default: return "in a call";
    }
}
