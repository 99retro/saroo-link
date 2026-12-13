// USB bring-up + serial monitor shared by the standalone test app (main.c) and the link module (fw-link).
#include <string.h>
#include <stdio.h>
#include "stm32h7xx.h"
#include "tusb.h"
#include "monitor.h"

uint32_t SystemCoreClock = 400000000;  // set by the bootloader, used by TinyUSB (turnaround calc)
static int hsi48_ok;

__attribute__((weak)) int mon_cmd(char *l) { (void)l; return 0; }
__attribute__((weak)) void mon_info_more(void) {}

static int wait_flag(volatile uint32_t *reg, uint32_t mask) {
  for (uint32_t t = 0; t < 1000000; t++)
    if (*reg & mask) return 1;
  return 0;
}

void mon_usb_hw_init(void) {
  // HSI48 (bootloader enables it; make sure) + USB kernel clock = HSI48
  RCC->CR |= RCC_CR_HSI48ON;
  hsi48_ok = wait_flag(&RCC->CR, RCC_CR_HSI48RDY);
  RCC->D2CCIP2R = (RCC->D2CCIP2R & ~RCC_D2CCIP2R_USBSEL_Msk) | (3u << RCC_D2CCIP2R_USBSEL_Pos);

  // CRS: trim HSI48 from USB SOF so FS timing stays in spec (bootloader leaves CRS off)
  RCC->APB1HENR |= RCC_APB1HENR_CRSEN;
  CRS->CFGR |= CRS_CFGR_SYNCSRC_Msk;  // 11 = USB2 (OTG_HS2, the FS port) SOF; 10 is USB1
  CRS->CR |= CRS_CR_AUTOTRIMEN | CRS_CR_CEN;

  // USB PHY supply detector on, USB regulator OFF. Measured on a V1.37B (12/12/2026): the bootloader leaves
  // USBREGEN on, the LQFP100 has no VDD50USB pin to feed that regulator, and D+ never rises until it is cleared.
  int was_on = PWR->CR3 & PWR_CR3_USBREGEN;
  PWR->CR3 = (PWR->CR3 | PWR_CR3_USB33DEN) & ~PWR_CR3_USBREGEN;
  for (volatile uint32_t i = 0; was_on && i < 4000000; i++) {}  // ~50 ms for the PHY supply to settle (knob)
  wait_flag(&PWR->CR3, PWR_CR3_USB33RDY);

  // Pins: PA11/PA12 AF10 (bootloader does it; repeat so this also works standalone)
  GPIOA->MODER = (GPIOA->MODER & ~(0xfu << 22)) | (0xau << 22);
  GPIOA->AFR[1] = (GPIOA->AFR[1] & ~(0xffu << 12)) | (0xaau << 12);
  GPIOA->OSPEEDR |= (0xfu << 22);

  RCC->AHB1ENR |= RCC_AHB1ENR_USB2OTGFSEN;
  RCC->AHB1LPENR &= ~RCC_AHB1LPENR_USB2OTGFSULPILPEN;  // H7 FS-PHY quirk (TinyUSB also does it)
  (void)RCC->AHB1ENR;
}

// Gives up when the port is closed or the host takes nothing for 200 ms: the link module runs this inside an
// interrupt, where waiting forever would freeze the stock firmware's threads.
void mon_write(const char *s, size_t n) {
  for (uint32_t t = mon_ms(); n && tud_cdc_connected() && mon_ms() - t < 200;) {
    uint32_t w = tud_cdc_write(s, n);
    if (w) t = mon_ms();
    s += w;
    n -= w;
    if (n) mon_pump(), tud_cdc_write_flush();
  }
}

void mon_puts(const char *s) {
  mon_write(s, strlen(s));
  tud_cdc_write_flush();
}

static void cmd_info(void) {
  char b[160];
  const uint32_t *uid = (const uint32_t *)UID_BASE;
  snprintf(b, sizeof b, "chip  : DEVID=0x%03lx REVID=0x%04lx UID=%08lx%08lx%08lx\r\n", DBGMCU->IDCODE & 0xfff,
           DBGMCU->IDCODE >> 16, uid[2], uid[1], uid[0]);
  mon_puts(b);
  snprintf(b, sizeof b, "clock : RCC_CFGR=0x%08lx PLL1DIVR=0x%08lx D2CCIP2R=0x%08lx\r\n", RCC->CFGR, RCC->PLL1DIVR,
           RCC->D2CCIP2R);
  mon_puts(b);
  snprintf(b, sizeof b, "usb   : HSI48=%s USB33=%s CRS_ISR=0x%08lx trim=%lu PWR_CR3=0x%08lx\r\n", hsi48_ok ? "ok" : "FAIL",
           PWR->CR3 & PWR_CR3_USB33RDY ? "ok" : "FAIL", CRS->ISR, (CRS->CR >> 8) & 0x3f, PWR->CR3);
  mon_puts(b);
  mon_info_more();
  snprintf(b, sizeof b, "uptime: %lu ms   build: " __DATE__ " " __TIME__ "\r\n", mon_ms());
  mon_puts(b);
}

// Probe a bus address without dying on a BusFault (BFHFNMIGN + FAULTMASK): returns 0 if it faulted.
static int probe_rd(uint32_t addr, int size, uint32_t *out) {
  SCB->CFSR = SCB_CFSR_BUSFAULTSR_Msk;
  SCB->CCR |= SCB_CCR_BFHFNMIGN_Msk;
  __set_FAULTMASK(1);
  *out = size == 1 ? *(volatile uint8_t *)addr : size == 2 ? *(volatile uint16_t *)addr : *(volatile uint32_t *)addr;
  __DSB();
  __set_FAULTMASK(0);
  SCB->CCR &= ~SCB_CCR_BFHFNMIGN_Msk;
  return !(SCB->CFSR & SCB_CFSR_BUSFAULTSR_Msk);
}

// rd <addr> [count] [1|2|4]  /  wr <addr> <val> [1|2|4]  /  dump <addr> <len> (raw bytes after "DUMP <len>\n")
static void cmd_mem(char *l) {
  char b[64], op = l[0];
  uint32_t a = 0, x = 1, sz = 4;
  int n = sscanf(l + (op == 'd' ? 4 : 2), "%lx %lx %lu", &a, &x, &sz);
  if (n < (op == 'r' ? 1 : 2) || (sz != 1 && sz != 2 && sz != 4)) return mon_puts("uso: rd a [n] [sz] | wr a v [sz] | dump a len\r\n");
  if (op == 'w') {
    if (sz == 1) *(volatile uint8_t *)a = x; else if (sz == 2) *(volatile uint16_t *)a = x; else *(volatile uint32_t *)a = x;
    return mon_puts("ok\r\n");
  }
  if (op == 'd') {
    snprintf(b, sizeof b, "DUMP %lu\n", x);
    mon_puts(b);
    for (uint32_t i = 0, v; i < x && tud_cdc_connected(); i++) {
      char c = probe_rd(a + i, 1, &v) ? v : 0xee;
      mon_write(&c, 1);
    }
    return (void)tud_cdc_write_flush();
  }
  for (uint32_t i = 0, v; i < x; i++, a += sz) {
    if (probe_rd(a, sz, &v)) snprintf(b, sizeof b, "%08lx: %0*lx\r\n", a, (int)sz * 2, v);
    else snprintf(b, sizeof b, "%08lx: FAULT\r\n", a);
    mon_puts(b);
  }
}

uint32_t mon_crc32(uint32_t c, const uint8_t *p, uint32_t n) {  // zlib's polynomial: the host checks with zlib.crc32
  c = ~c;
  while (n--) {
    c ^= *p++;
    for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xedb88320u & -(c & 1));
  }
  return ~c;
}

static void put_crc(uint32_t a, uint32_t n) {
  char b[24];
  snprintf(b, sizeof b, "crc %08lx\r\n", mon_crc32(0, (const uint8_t *)a, n));
  mon_puts(b);
}

// load <addr> <len>: raw bytes follow the "LOAD" line; answers the CRC32 of what landed in memory.
static void cmd_load(uint32_t a, uint32_t n) {
  mon_puts("LOAD\n");
  for (uint32_t i = 0, t = mon_ms(); i < n;) {
    mon_pump();
    uint32_t k = tud_cdc_read((uint8_t *)a + i, n - i);
    if (k) i += k, t = mon_ms();
    else if (mon_ms() - t > 3000) break;  // host went quiet: the CRC will not match
  }
  put_crc(a, n);
}

static void handle_line(char *l) {
  uint32_t a, n;
  if (!strcmp(l, "info")) cmd_info();
  else if (!strncmp(l, "rd ", 3) || !strncmp(l, "wr ", 3) || !strncmp(l, "dump ", 5)) cmd_mem(l);
  else if (sscanf(l, "load %lx %lx", &a, &n) == 2) cmd_load(a, n);
  else if (sscanf(l, "crc %lx %lx", &a, &n) == 2) put_crc(a, n);
  else if (mon_cmd(l)) {
  } else if (*l) {
    mon_puts("eco: ");
    mon_puts(l);
    mon_puts("\r\n");
  }
  mon_puts("SAROO> ");
  // The echo went out as a packet of its own, and the answer waits behind it for a turn of the USB stack: give
  // it that turn now (a few ms at most) instead of at the caller's next one, a whole RTOS tick later.
  for (uint32_t t = mon_ms(); tud_cdc_connected() && tud_cdc_write_available() < CFG_TUD_CDC_TX_BUFSIZE && mon_ms() - t < 3;) mon_pump(), tud_cdc_write_flush();
}

void mon_poll(void) {
  static char line[640];  // net: 255 bytes in hex
  static size_t len;
  static int greeted;
  if (!tud_cdc_connected()) {
    greeted = 0;
    return;
  }
  if (!greeted) {
    greeted = 1;
    mon_puts("\r\n*** SAROO USB OK (saroo-net) ***\r\n");
    cmd_info();
    mon_puts("comandos: info, rd, wr, dump, load, crc (+ os do firmware)\r\nSAROO> ");
  }
  for (uint32_t t = mon_ms();;) {
    while (tud_cdc_available()) {
      char c = (char)tud_cdc_read_char();
      t = mon_ms();
      if (c == '\r' || c == '\n') {
        mon_puts("\r\n");
        line[len] = 0;
        len = 0;
        handle_line(line);
      } else if ((c == 0x7f || c == 0x08) && len) {
        len--;
        mon_puts("\b \b");
      } else if (c >= 0x20 && len < sizeof line - 1) {
        line[len++] = c;
        tud_cdc_write_char(c);
        tud_cdc_write_flush();
      }
    }
    // A line longer than a USB packet is a program's, and its other packets are on the way: take them now
    // rather than one per turn of the caller. Nobody types 60 characters and stops.
    if (len < 60 || mon_ms() - t >= 2) break;
    mon_pump();
  }
}
