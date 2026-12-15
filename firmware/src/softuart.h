// The NetLink modem's UART without the FPGA's help: a block of the cartridge's SDRAM that a game's serial driver
// reads and writes in the place of the 16550 at 0x25895001, and that the Link visits through the SAROO's monitor
// (dump/load). For homebrew built from source with its two register functions pointed here (homebrew/); a game on
// a disc talks to the real address, which only a bitstream with fpga/netuart.v answers.
//
// Two rings of 256 bytes with one-byte indices, each byte of the block written by one side only: nothing to
// lock, and nothing a half-done write can tear. The Link's half comes first and the Saturn's second because the
// monitor moves memory upwards: a ring's bytes land before the index that announces them (load), and an index is
// read before the bytes it speaks for (dump).
//
// Plain C up to the #ifdef: the same file is compiled into the game (SH-2, no C library) and into the Link.
#pragma once
#include <stdint.h>

#define SOFT_SS 0x22F60000u   // the Saturn's view, cache-through
#define SOFT_MCU 0x61F60000u  // the SAROO's MCU's
enum {
    SOFT_RX = 0x000,       // the Link's: bytes for the game
    SOFT_RX_HEAD = 0x100,  //   where the next one goes
    SOFT_TX_TAIL = 0x101,  //   how far the game's bytes were taken
    SOFT_LINES = 0x102,    //   CTS DSR RI DCD (modem.h: MODEM_*)
    SOFT_MAGIC = 0x104,    //   "SNET": the Link is looking after this block
    SOFT_TX_HEAD = 0x108,  // the Saturn's: where its next byte goes
    SOFT_RX_TAIL = 0x109,  //   how far it read
    SOFT_SEEN = 0x10A,     //   the lines at the last read of MSR, for its "changed" bits
    SOFT_REG = 0x10C,      //   the 16550's eight registers as written (4 is MCR: DTR, RTS)
    SOFT_TX = 0x114,       //   bytes from the game
    SOFT_END = 0x214,
};

static inline int soft_there(const volatile uint8_t *b) {
    return b[SOFT_MAGIC] == 'S' && b[SOFT_MAGIC + 1] == 'N' && b[SOFT_MAGIC + 2] == 'E' && b[SOFT_MAGIC + 3] == 'T';
}

// A 16550's register, read by the game.
static inline uint8_t soft_reg_read(volatile uint8_t *b, int reg) {
    switch (reg) {
        case 0: {  // RBR
            uint8_t tail = b[SOFT_RX_TAIL], c;
            if (b[SOFT_REG + 3] & 0x80 || tail == b[SOFT_RX_HEAD]) return 0;  // the divisor latch; nothing there
            c = b[SOFT_RX + tail];
            b[SOFT_RX_TAIL] = tail + 1;
            return c;
        }
        case 2: return 0xC1;  // IIR: FIFOs on, nothing pending (no interrupt here: the driver polls)
        case 5:               // LSR: data ready; THR and transmitter empty while the ring has room
            return (b[SOFT_RX_HEAD] != b[SOFT_RX_TAIL]) | ((uint8_t)(b[SOFT_TX_HEAD] + 1) != b[SOFT_TX_TAIL] ? 0x60 : 0);
        case 6: {  // MSR: the lines above, what changed below (RI: only its trailing edge)
            uint8_t now = b[SOFT_LINES] & 15, was = b[SOFT_SEEN] & 15;
            b[SOFT_SEEN] = now;
            return now << 4 | ((now ^ was) & 11) | (was & ~now & 4);
        }
        default: return b[SOFT_REG + (reg & 7)];
    }
}

static inline void soft_reg_write(volatile uint8_t *b, int reg, uint8_t value) {
    if (reg == 0) {  // THR
        uint8_t head = b[SOFT_TX_HEAD];
        if (b[SOFT_REG + 3] & 0x80 || (uint8_t)(head + 1) == b[SOFT_TX_TAIL]) return;  // the divisor; or full, which LSR said
        b[SOFT_TX + head] = value;
        b[SOFT_TX_HEAD] = head + 1;
        return;
    }
    if (reg == 2 && value & 2) b[SOFT_RX_TAIL] = b[SOFT_RX_HEAD];  // FCR: drop what was received
    b[SOFT_REG + (reg & 7)] = value;
}

#ifdef __cplusplus
#include <stddef.h>
#include <string.h>

struct SoftUart {
    bool (*read)(uint32_t at, uint8_t *dst, uint32_t n);  // of the block, at = an offset in it
    bool (*write)(uint32_t at, const uint8_t *src, uint32_t n);
    uint8_t mine[SOFT_TX_HEAD];  // the Link's half as last written
};

// One visit, as netlink.h's NetLink::visit wants it (and as monitor_proto.h's cart_net does it with the FPGA).
// A block that is not as we left it (the SAROO started again, the first visit) is laid out anew: the call in
// course, if any, loses what was on its way.
static bool soft_visit(SoftUart &u, uint8_t lines, const uint8_t *out, size_t n, size_t &taken, uint8_t &mcr, uint8_t *in, size_t &in_n) {
    uint8_t now[SOFT_END - SOFT_RX_HEAD];
    taken = in_n = mcr = 0;
    if (!u.read(SOFT_RX_HEAD, now, sizeof now)) return false;
    if (memcmp(now, u.mine + SOFT_RX_HEAD, SOFT_TX_HEAD - SOFT_RX_HEAD) || memcmp(now + SOFT_MAGIC - SOFT_RX_HEAD, "SNET", 4)) {
        uint8_t clean[SOFT_TX] = {};  // ours and the Saturn's indices and registers: this once we write its half too
        memcpy(clean + SOFT_MAGIC, "SNET", 4);
        clean[SOFT_LINES] = clean[SOFT_SEEN] = lines;
        memcpy(u.mine, clean, sizeof u.mine);
        return u.write(0, clean, sizeof clean);
    }
    const uint8_t *saturn = now + SOFT_TX_HEAD - SOFT_RX_HEAD;
    uint8_t &rx_head = u.mine[SOFT_RX_HEAD], &tx_tail = u.mine[SOFT_TX_TAIL], before[4];
    memcpy(before, u.mine + SOFT_RX_HEAD, 4);
    mcr = saturn[SOFT_REG + 4 - SOFT_TX_HEAD];
    while (tx_tail != saturn[0] && in_n < 255) in[in_n++] = saturn[SOFT_TX - SOFT_TX_HEAD + tx_tail++];
    for (uint8_t rx_tail = saturn[SOFT_RX_TAIL - SOFT_TX_HEAD]; taken < n && (uint8_t)(rx_head + 1) != rx_tail; taken++) u.mine[SOFT_RX + rx_head++] = out[taken];
    u.mine[SOFT_LINES] = lines;
    bool ok = taken ? u.write(0, u.mine, SOFT_MAGIC)  // the whole ring: one load, its bytes before their index
                    : !memcmp(before, u.mine + SOFT_RX_HEAD, 4) || u.write(SOFT_RX_HEAD, u.mine + SOFT_RX_HEAD, 4);
    if (!ok) memcpy(u.mine + SOFT_RX_HEAD, before, 4);  // not said: the same again at the next visit
    return ok;
}
#endif
