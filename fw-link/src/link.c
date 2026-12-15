// SAROO link module: a USB CDC port that lives beside the STOCK mcuapp.bin, without rebuilding it.
// A small hook grafted onto the stock image (hook.S) loads this file from /SAROO/mculink.bin into D3 SRAM right
// after the SD card is mounted and calls link_init. We take the unused OTG_FS vector and one RTX thread of the
// stock kernel; nothing else is touched. The thread is what lets us use the stock FatFs (its SD driver waits on
// RTX semaphores) under the stock file lock.
#include <stdio.h>
#include <string.h>
#include "stm32h7xx.h"
#include "tusb.h"
#include "monitor.h"

// Entry points inside the stock mcuapp.bin of firm_v0.9 (sha256 5dc0f912...), found by disassembly: RE.md.
// tools/saroo.py refuses to patch any other build, so these cannot silently point at the wrong code.
#define STOCK(addr, ret, ...) ((ret (*)(__VA_ARGS__))((addr) | 1))
#define s_f_open      STOCK(0x3b14, int, void *, const char *, int)
#define s_f_read      STOCK(0x3e5c, int, void *, void *, uint32_t, uint32_t *)
#define s_f_write     STOCK(0x41f4, int, void *, const void *, uint32_t, uint32_t *)
#define s_f_close     STOCK(0x3874, int, void *)
#define s_f_unlink    STOCK(0x410a, int, const char *)
#define s_f_lseek     STOCK(0x38a8, int, void *, uint64_t)
#define s_f_opendir   STOCK(0x3dc4, int, void *, const char *)   // DIR is 0x50 bytes
#define s_f_readdir   STOCK(0x3fce, int, void *, void *)         // FILINFO is 0x120: size +0, attrib +12, name +26
#define s_f_closedir  STOCK(0x3892, int, void *)
#define s_fs_lock     STOCK(0x56b8, void, void)
#define s_fs_unlock   STOCK(0x5728, void, void)
#define s_osThreadNew STOCK(0x9ac4, void *, void (*)(void *), void *, const void *)
#define s_osDelay     STOCK(0x8f44, int, uint32_t)
#define FIL_SIZE(fp)  (((uint32_t *)(fp))[4])  // FIL.obj.objsize, low word

// FatFs in the stock app is not reentrant, and worse: one long-name buffer and one sector window for every caller.
// Its CD reader takes the stock file lock; its Saturn command thread (sirq_task: the menu's lists, opening a game)
// does not, so a file call of ours in the middle of one of its lookups made the menu open the wrong file ("Erro ao
// inicializar o jogo! 65531" on the console, 13/12/2026). Each call of ours therefore runs only while that thread
// sleeps on its semaphore, with the interrupt that wakes it (EXTI1, the FPGA's request line) held back in the NVIC:
// a Saturn command that arrives meanwhile stays pending and is served when the call ends. Then the stock lock.
// Stock v0.9: sem_wait_irq at 0x2000ce88 (EXTI1_IRQHandler, 0x806). RTX5 semaphore: +8 first waiter, +12 tokens.
// ponytail: one call can hold a command back for as long as the card takes (a 4 KB write: tens of ms). Fine for
// the menu; a game mid-play is better left alone, which is the Link's side of the bargain (cart_files_ok).
#define SEM_WAIT_IRQ (*(volatile uint32_t **)0x2000ce88)
static uint32_t gate_waits, gate_refusals;
static int gate(void) {
  for (int tries = 0; tries < 300; tries++) {  // 3 s of 10 ms ticks
    NVIC_DisableIRQ(EXTI1_IRQn);
    if (SEM_WAIT_IRQ[2] && !(uint16_t)SEM_WAIT_IRQ[3]) return s_fs_lock(), 1;
    NVIC_EnableIRQ(EXTI1_IRQn);
    gate_waits++;
    s_osDelay(1);
  }
  gate_refusals++;
  return 0;
}
#define LOCKED(call)  ({ r = 98; if (gate()) { r = (call); s_fs_unlock(); NVIC_EnableIRQ(EXTI1_IRQn); } r; })

extern uint32_t _sbss, _ebss;
#define CRUMB ((volatile uint32_t *)0x3800b000)  // [0],[1] hook; [2] init stage; [3] interrupts served. Survives reset.
void link_init(void);
void link_irq(void);

__attribute__((section(".header"), used)) volatile struct {
  uint32_t magic;       // "SLNK"
  void (*init)(void);
  void (*irq)(void);
  uint32_t armed;       // host tool: 0xb007b007 = module preloaded over USB, run it once without the SD file
} link_hdr = {0x4b4e4c53, link_init, link_irq, 0};

// No SysTick of our own (RTX owns it): milliseconds from the cycle counter. Good while called every few seconds.
uint32_t mon_ms(void) {
  static uint32_t last, frac, ms;
  uint32_t now = DWT->CYCCNT;
  frac += now - last;
  last = now;
  ms += frac / 400000;
  frac %= 400000;
  return ms;
}

void mon_pump(void) { tud_task(); }

// ---- the Saturn side. The stock ssfirm (v0.9) runs in place from the cartridge SDRAM, which we can write: the
// agent (ss-agent/agent.S) goes into free SDRAM and one literal of ssfirm's game start is pointed at it. See
// RE.md section 10. The Saturn and everything it keeps there are big-endian.
#include "agent_blob.h"
#include "control_blob.h"
#define SS(a) ((volatile uint8_t *)(0x61000000 + ((a) & 0xffffff)))  // Saturn 0x02000000 + a
#define SS_LITERAL  0x02006344  // read_1st's literal with patch_game's address
#define PATCH_GAME  0x020073cc
#define CHEAT_PATCH 0x020065d8
#define AGENT       0x02f00000
#define A_REQ (AGENT + 0x404)
#define A_DONE (AGENT + 0x408)
#define A_LAUNCHES (AGENT + 0x414)
#define A_CALLS (AGENT + 0x42c)
#define A_ENABLED (AGENT + 0x41c)
#define A_LIST (AGENT + 0x1000)
#define A_SNAP (AGENT + 0x2000)
#define CONTROL     0x02f20000  // ss-agent/control.S: reset and the menu's virtual controller (vpad at +0x40)
#define PAD_LITERAL 0x0200301c  // conio_getc's literal with pad_read's address
#define PAD_READ    0x020010e2
#define MENU_FORMAT 0x02009500  // "MCU:%06x        SS:%06x        FPGA:%02x": the menu's bottom line, printed at menu start
#define MENU_LINE   0x02011770  // ver_buf: that line as the menu draws it
static uint32_t injections;

static uint32_t be32(volatile uint8_t *p) { return p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static void put32(volatile uint8_t *p, uint32_t v) {
  for (int i = 0; i < 4; i++) p[i] = v >> (24 - 8 * i);
}

static int ssfirm_known(void) {  // the stock v0.9 image, by the code of its CHEAT_patch
  static const uint8_t cheat_patch[8] = {0x00, 0x02, 0x63, 0x03, 0xcb, 0xf0, 0x40, 0x0e};
  for (int i = 0; i < 8; i++)
    if (SS(CHEAT_PATCH)[i] != cheat_patch[i]) return 0;
  return 1;
}

// tv <text>: up to 40 characters on the bottom line of the SAROO's menu (where it shows its versions), for the
// Link to say where it is on the network. Both the text the menu prints at its start and the line already on
// screen (drawn again whenever the menu redraws its status). Gone at power off, like everything here.
static void cmd_tv(const char *text) {
  if (!ssfirm_known()) return mon_puts("err: not ssfirm v0.9\r\n");
  for (int i = 0, end = 0; i <= 40; i++) {
    char c = end || i == 40 ? 0 : text[i] == '%' ? ' ' : text[i];
    end |= !c;
    SS(MENU_FORMAT)[i] = SS(MENU_LINE)[i] = c;
  }
  mon_puts("ok\r\n");
}

// The Saturn's CPU caches what it reads and we write behind its back, so the literal has to change before the
// Saturn first reads it: at power on, host or no host (patched with a game already started once, the old value
// stayed in use: seen on the console). What says whether there is a host is a word the agent reads uncached:
// without one, a game start is exactly the stock call and nothing else of ours runs.
// The stock app loads ssfirm once, at boot, so the writing normally happens once; it is checked a few times a second.
static void agent_tick(void) {
  if (be32(SS(SS_LITERAL)) == AGENT) put32(SS(A_ENABLED), tud_mounted());
  if (be32(SS(SS_LITERAL)) != PATCH_GAME || !ssfirm_known()) return;  // in place, or another ssfirm: left alone
  for (uint32_t i = 0; i < sizeof agent_blob; i++) SS(AGENT)[i] = agent_blob[i];
  for (int i = 0; i < 8; i++) SS(A_LIST)[i] = 0;
  for (uint32_t i = 0; i < sizeof agent_blob; i++)
    if (SS(AGENT)[i] != agent_blob[i]) return;
  put32(SS(SS_LITERAL), AGENT);  // last: until here the Saturn still calls the real patch_game
  injections++;
  // The menu's virtual controller (the Link's buttons and reset), at the same moment and for the same reason.
  for (uint32_t i = 0; i < sizeof control_blob; i++) SS(CONTROL)[i] = control_blob[i];
  for (uint32_t i = 0; i < sizeof control_blob; i++)
    if (SS(CONTROL)[i] != control_blob[i]) return;
  if (be32(SS(PAD_LITERAL)) == PAD_READ) put32(SS(PAD_LITERAL), CONTROL + 0x40);
}

// snap <len> [ms]: one snapshot of the list at A_LIST, answered like dump. "DUMP 0" when the Saturn did not answer
// in time; the request is then withdrawn, so the list may be rewritten (after a few ms: a copy may be in flight).
static void cmd_snap(uint32_t len, uint32_t ms) {
  char b[24];
  // A request's number is never used twice. The agent copies after the game's interrupt (deferred), so a copy
  // for a request withdrawn below can still be on its way seconds later; with done + 1 as the number, the next
  // request had the same one, and that late copy, of a list since rewritten, passed for its answer (13/12/2026:
  // an achievement of Daytona USA unlocked by itself, its two bytes read from the wrong places).
  static uint32_t id;
  uint32_t done = be32(SS(A_DONE)), t = mon_ms(), total = 0;
  if (++id == done) ++id;
  // The copy runs inside the game's interrupt at about 3 us per byte (console, 12/12/2026): 32 KB at once froze
  // Daytona USA. A list that asks for more than 4 KB is refused here, whoever wrote it.
  for (uint32_t i = 0; i < 0x1000 && be32(SS(A_LIST) + i + 4); i += 8) total += be32(SS(A_LIST) + i + 4);
  if (total > 0x1000) return mon_puts("err: list over 4 KB\r\n");
  put32(SS(A_REQ), id);
  // Waits a tick between looks. A tight loop of reads here (as before 13/12/2026) kept the SDRAM busy for up to a
  // video field ten times a second while the agent copied into it from inside the game's interrupt, which
  // stretches that interrupt: the suspect for Daytona USA freezing after minutes with RetroAchievements on.
  // ponytail: the answer comes up to one 10 ms tick late; fine at the Link's ten snapshots a second.
  while (be32(SS(A_DONE)) != id && mon_ms() - t < ms) s_osDelay(1);
  if (be32(SS(A_DONE)) != id) put32(SS(A_REQ), be32(SS(A_DONE))), len = 0;
  snprintf(b, sizeof b, "DUMP %lu\n", len);
  mon_puts(b);
  mon_write((const char *)SS(A_SNAP), len);
  tud_cdc_write_flush();
}

// net <ctl> [hex bytes]: one visit to the NetLink UART (net.h), answered like dump.
#define NET_DATA (*(volatile uint16_t *)0x60000030)
#define NET_STAT (*(volatile uint16_t *)0x60000032)
#include "net.h"
static void cmd_net(uint32_t ctl, const char *hex) {
  static uint8_t out[3 + 255];
  char b[24];
  uint32_t n = net_visit(ctl, hex, out, sizeof out);
  if (!n) return mon_puts("err: no netlink\r\n");
  snprintf(b, sizeof b, "DUMP %lu\n", n);
  mon_puts(b);
  mon_write((const char *)out, n);
  tud_cdc_write_flush();
}

void mon_info_more(void) {
  char b[100];
  snprintf(b, sizeof b, "link  : beside the stock app (vector table at 0x%08lx, reset 0x%08lx)\r\n", SCB->VTOR,
           *(uint32_t *)4);
  mon_puts(b);
  if (be32(SS(SS_LITERAL)) == AGENT)
    snprintf(b, sizeof b, "agent : in place (%lu), games started %lu, snapshots %lu\r\n", injections, be32(SS(A_LAUNCHES)),
             be32(SS(A_DONE)));
  else snprintf(b, sizeof b, "agent : not in place (literal %08lx)\r\n", be32(SS(SS_LITERAL)));
  mon_puts(b);
  snprintf(b, sizeof b, "gate  : waited %lu, refused %lu\r\n", gate_waits, gate_refusals);
  mon_puts(b);
}

// snap <len> [ms] (see cmd_snap) / tv <text> (see cmd_tv) / net <ctl> [hex] (see cmd_net)
// fput <len> <path> (raw bytes follow "FPUT") / fget <path> / fread <off> <len> <path> (both answer like dump)
// fwrite <off> <len> <path>: like fput, but into the file as it is (made if missing, never cut short). The stock app
// keeps SS_SAVE.BIN and SS_MEMS.BIN open for good: written in place they keep their clusters and its handles stay
// true; a new file under the same name (fput) would leave it writing into clusters that are no longer the file's.
// ls <dir> / frm <path> / mkdir <path> / mv <from>|<to> ('|' is never in a FAT name; spaces are) / reboot
int ff_link_mkdir(const char *path);
int ff_link_rename(const char *from, const char *to);
int mon_cmd(char *l) {
  // The stock firmware fills these as structures and by DMA: on a word boundary, wherever the linker puts
  // their neighbours (an odd address here faulted the whole SAROO at the first ls).
  static uint32_t fil[64];
  static uint8_t buf[4096] __attribute__((aligned(32)));
  char b[40];
  uint32_t n, k, off, crc = 0;
  int r, at = 0;
  if (!strncmp(l, "tv ", 3)) return cmd_tv(l + 3), 1;
  if (sscanf(l, "net %lx %n", &n, &at) == 1) return cmd_net(n, at ? l + at : ""), 1;
  k = 100;
  if (sscanf(l, "snap %lx %lu", &n, &k) >= 1) {
    cmd_snap(n > 0xe000 ? 0xe000 : n, k);
    return 1;
  }
  if (sscanf(l, "fread %lx %lx %n", &off, &n, &at) == 2 && at) {
    if (LOCKED(s_f_open(fil, l + at, 1))) goto err;
    LOCKED(s_f_lseek(fil, off));
    k = FIL_SIZE(fil) > off ? FIL_SIZE(fil) - off : 0;  // ponytail: 32-bit offsets, fine for disc headers
    if (n > k) n = k;
    snprintf(b, sizeof b, "DUMP %lu\n", n);
    mon_puts(b);
    for (; n && !r; n -= k) {
      LOCKED(s_f_read(fil, buf, n < sizeof buf ? n : sizeof buf, &k));
      if (r || !k) break;
      mon_write((char *)buf, k);
    }
    tud_cdc_write_flush();
    LOCKED(s_f_close(fil));
    return 1;
  }
  if (!strncmp(l, "ls ", 3)) {
    static uint8_t info[0x120] __attribute__((aligned(8)));
    if (LOCKED(s_f_opendir(fil, l + 3))) goto err;
    while (!LOCKED(s_f_readdir(fil, info)) && info[26]) {
      snprintf((char *)buf, 300, "%c %10lu %s\r\n", info[12] & 0x10 ? 'd' : 'f', *(uint32_t *)info, (char *)info + 26);
      mon_puts((char *)buf);
    }
    LOCKED(s_f_closedir(fil));
    return 1;
  }
  off = ~0u;
  if ((sscanf(l, "fput %lx %n", &n, &at) == 1 || sscanf(l, "fwrite %lx %lx %n", &off, &n, &at) == 2) && at) {
    if (LOCKED(s_f_open(fil, l + at, off == ~0u ? 0x0a : 0x12))) goto err;  // FA_WRITE | FA_CREATE_ALWAYS / FA_OPEN_ALWAYS
    if (off != ~0u && LOCKED(s_f_lseek(fil, off))) {
      int e = r;
      LOCKED(s_f_close(fil));
      r = e;
      goto err;
    }
    mon_puts("FPUT\n");
    for (uint32_t got = 0, t = mon_ms(); n && !r;) {
      mon_pump();
      got += tud_cdc_read(buf + got, (n < sizeof buf ? n : sizeof buf) - got);
      if (got == (n < sizeof buf ? n : sizeof buf)) {
        crc = mon_crc32(crc, buf, got);
        LOCKED(s_f_write(fil, buf, got, &k));
        n -= got, got = 0, t = mon_ms();
      } else if (mon_ms() - t > 3000) r = 99;  // host went quiet
    }
    int w = r;
    LOCKED(s_f_close(fil));
    snprintf(b, sizeof b, "crc %08lx err %d\r\n", crc, w ? w : r);
    mon_puts(b);
  } else if (!strncmp(l, "fget ", 5)) {
    if (LOCKED(s_f_open(fil, l + 5, 1))) goto err;
    snprintf(b, sizeof b, "DUMP %lu\n", FIL_SIZE(fil));
    mon_puts(b);
    do {
      LOCKED(s_f_read(fil, buf, sizeof buf, &k));
      mon_write((char *)buf, r ? 0 : k);
    } while (!r && k == sizeof buf && tud_cdc_connected());
    tud_cdc_write_flush();
    LOCKED(s_f_close(fil));
  } else if (!strncmp(l, "frm ", 4)) {
    LOCKED(s_f_unlink(l + 4));
    goto err;
  } else if (!strncmp(l, "mkdir ", 6)) {
    LOCKED(ff_link_mkdir(l + 6));
    goto err;
  } else if (!strncmp(l, "mv ", 3) && strchr(l, '|')) {
    char *to = strchr(l, '|');
    *to++ = 0;
    LOCKED(ff_link_rename(l + 3, to));
    goto err;
  } else if (!strcmp(l, "reboot") || !strcmp(l, "reboot!")) {
    // The stock app reloads ssfirm when it starts, under a Saturn that may be running it: the menu hangs, a game
    // loses the agent (console, 13/12/2026), and only the RESET button brings it back. Refused while the agent or
    // the menu's controller is being called; "reboot!" when the Saturn is known to be off or frozen.
    uint32_t a = be32(SS(A_CALLS)), v = be32(SS(CONTROL + 0x104));
    s_osDelay(100);
    if (!l[6] && (be32(SS(A_CALLS)) != a || be32(SS(CONTROL + 0x104)) != v)) {
      mon_puts("err: the Saturn is running (reboot! to force)\r\n");
      return 1;
    }
    mon_puts("reboot -> bootloader\r\n");
    s_osDelay(5);
    NVIC_SystemReset();
  } else return 0;
  return 1;
err:
  snprintf(b, sizeof b, "err %d\r\n", r);
  mon_puts(b);
  return 1;
}

// OTG_FS vector: only queues events for the thread. Own stack: the stock main stack is 1 KB.
void link_isr(void) {
  CRUMB[3]++;
  tud_int_handler(0);
}
__attribute__((naked)) void link_irq(void) {
  __asm__("mov r0, sp\n ldr sp, =_estack\n push {r0, lr}\n bl link_isr\n pop {r0, lr}\n mov sp, r0\n bx lr\n");
}

// All USB work and every command run here, in a thread of the stock RTX kernel (10 ms tick).
static void link_thread(void *arg) {
  (void)arg;
  for (uint32_t turn = 0;; turn++) {
    tud_task();
    if (tud_cdc_available()) IWDG1->KR = 0xaaaa;  // bench dead-man switch: only a talking host feeds the watchdog
    mon_poll();
    if (turn > 200 && turn % 25 == 0) agent_tick();  // not in the first seconds: the stock app is still setting up
    s_osDelay(1);
  }
}

void link_spawn(void) {
  static uint64_t stack[1024];
  static const struct {  // CMSIS-RTOS2 osThreadAttr_t
    const char *name;
    uint32_t attr_bits;
    void *cb_mem;
    uint32_t cb_size;
    void *stack_mem;
    uint32_t stack_size;
    int32_t priority;
    uint32_t tz_module, reserved;
  } attr = {"link", 0, 0, 0, stack, sizeof stack, 16 /* osPriorityBelowNormal: above the stock shell */, 0, 0};
  CRUMB[2] = s_osThreadNew(link_thread, 0, &attr) ? 4 : 5;
}

void link_start(void) {
  for (uint32_t *p = &_sbss; p < &_ebss;) *p++ = 0;
  CRUMB[2] = 1, CRUMB[3] = 0;
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->LAR = 0xc5acce55;
  DWT->CYCCNT = 0;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

  mon_usb_hw_init();
  *(volatile uint32_t *)((16 + OTG_FS_IRQn) * 4) = (uint32_t)link_irq;  // the stock table lives in ITCM RAM
  NVIC_SetPriority(OTG_FS_IRQn, 15);  // lowest: never delays the stock app's FPGA/SD interrupts
  CRUMB[2] = 2;
  if (tusb_init()) tud_connect(), CRUMB[2] = 3;
}

// Called by the hook from the stock main_task thread. USB init runs on our own stack (interrupt stack is the top
// 8 KB); the thread is created back on the caller's stack so RTX never sees a thread with a foreign stack pointer.
__attribute__((naked)) void link_init(void) {
  __asm__("push {r4, lr}\n mov r4, sp\n ldr sp, =_estack - 8192\n bl link_start\n mov sp, r4\n bl link_spawn\n"
          "pop {r4, pc}\n");
}
