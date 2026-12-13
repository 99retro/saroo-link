// The NetLink's telephone line: the modem (modem.h) between the UART in the SAROO's FPGA and a TCP connection.
// A call out is a connection to another Link, or to an emulator (Yabause and Kronos speak the same raw bytes);
// a call in is a connection to our port. Plain BSD sockets, so tools/netlink_test.cpp runs two of these against
// each other on a computer.
//
// As in the emulators, the caller hears CONNECT when the TCP connection is up, which is before the other side
// has answered its RING: what it sends until then is lost, as on a line that is still ringing.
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
    char peer[64] = "";    // who a number that says nothing by itself calls: "host" or "host:port"
    uint16_t port = 1337;  // where we answer

    Modem modem;
    int listener = -1, call = -1;
    bool connecting = false, failed = false;
    uint8_t lines = MODEM_CTS | MODEM_DSR;
    uint8_t queue[2048];  // towards the Saturn
    size_t queued = 0;
};

static void netlink_close(NetLink &n) {
    if (n.call >= 0) close(n.call);
    n.call = -1;
    n.connecting = false;
}

static void netlink_socket_options(int s) {
    int on = 1;
    fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);  // a game's packets are a few bytes and want to go now
}

// "...*192,168,1,10*1337" says where by itself; anything else calls the peer of the settings.
static void netlink_dial(const char *number, void *ctx) {
    NetLink &n = *(NetLink *)ctx;
    char host[64], port_text[8];
    uint16_t port = 1337;
    if (!modem_number_address(number, host, sizeof host, port)) {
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
            else modem_connected(n.modem);
        }
    } else if (n.call >= 0 && n.queued < sizeof n.queue) {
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
