// SAROO USB test app.
// Loaded by the stock SAROO bootloader from /SAROO/mcuapp.bin into ITCM (0x00000000) and jumped to.
// The bootloader already set: clocks (CPU 400 MHz, AHB 200 MHz), HSI48 on, USB kernel clock = HSI48,
// PWR USB33DEN/USBREGEN, GPIOA PA10/11/12 = AF10 (OTG_FS), OTG2_FS clock enabled. PC13 = LED.
// Goal: enumerate as a USB CDC serial port on the host so we know the micro-USB works on this board.
#include <string.h>
#include <stdio.h>
#include "stm32h7xx.h"
#include "tusb.h"

uint32_t SystemCoreClock = 400000000;  // set by the bootloader, used by TinyUSB (turnaround calc)

static volatile uint32_t ms;
void SysTick_Handler(void) { ms++; }
void OTG_FS_IRQHandler(void) { tud_int_handler(0); }

static void led(int on) { GPIOC->BSRR = on ? (1u << 13) : (1u << (13 + 16)); }

static int wait_flag(volatile uint32_t *reg, uint32_t mask) {
  for (uint32_t t = 0; t < 1000000; t++)
    if (*reg & mask) return 1;
  return 0;
}

static int usb33_ok, hsi48_ok;

static void usb_hw_init(void) {
  // HSI48 (bootloader enables it; make sure) + USB kernel clock = HSI48
  RCC->CR |= RCC_CR_HSI48ON;
  hsi48_ok = wait_flag(&RCC->CR, RCC_CR_HSI48RDY);
  RCC->D2CCIP2R = (RCC->D2CCIP2R & ~RCC_D2CCIP2R_USBSEL_Msk) | (3u << RCC_D2CCIP2R_USBSEL_Pos);

  // CRS: trim HSI48 from USB SOF so FS timing stays in spec (bootloader leaves CRS off)
  RCC->APB1HENR |= RCC_APB1HENR_CRSEN;
  CRS->CFGR = (CRS->CFGR & ~CRS_CFGR_SYNCSRC_Msk) | CRS_CFGR_SYNCSRC_1;  // 10 = USB2 OTG_FS SOF
  CRS->CR |= CRS_CR_AUTOTRIMEN | CRS_CR_CEN;

  // USB PHY supply detector
  PWR->CR3 |= PWR_CR3_USB33DEN;
  usb33_ok = wait_flag(&PWR->CR3, PWR_CR3_USB33RDY);

  // Pins: PA11/PA12 AF10 (bootloader does it; repeat so this app also works standalone)
  GPIOA->MODER = (GPIOA->MODER & ~(0xfu << 22)) | (0xau << 22);
  GPIOA->AFR[1] = (GPIOA->AFR[1] & ~(0xffu << 12)) | (0xaau << 12);
  GPIOA->OSPEEDR |= (0xfu << 22);

  RCC->AHB1ENR |= RCC_AHB1ENR_USB2OTGFSEN;
  RCC->AHB1LPENR &= ~RCC_AHB1LPENR_USB2OTGFSULPILPEN;  // H7 FS-PHY quirk (TinyUSB also does it)
  (void)RCC->AHB1ENR;
}

static void cdc_puts(const char *s) {
  size_t n = strlen(s);
  while (n) {
    uint32_t w = tud_cdc_write(s, n);
    s += w;
    n -= w;
    if (n) tud_task(), tud_cdc_write_flush();
  }
  tud_cdc_write_flush();
}

static void cmd_info(void) {
  char b[160];
  const uint32_t *uid = (const uint32_t *)UID_BASE;
  snprintf(b, sizeof b, "chip  : DEVID=0x%03lx REVID=0x%04lx UID=%08lx%08lx%08lx\r\n", DBGMCU->IDCODE & 0xfff,
           DBGMCU->IDCODE >> 16, uid[2], uid[1], uid[0]);
  cdc_puts(b);
  snprintf(b, sizeof b, "clock : RCC_CFGR=0x%08lx PLL1DIVR=0x%08lx D2CCIP2R=0x%08lx\r\n", RCC->CFGR, RCC->PLL1DIVR,
           RCC->D2CCIP2R);
  cdc_puts(b);
  snprintf(b, sizeof b, "usb   : HSI48=%s USB33=%s CRS_ISR=0x%08lx trim=%lu\r\n", hsi48_ok ? "ok" : "FAIL",
           usb33_ok ? "ok" : "FAIL", CRS->ISR, (CRS->CR >> 8) & 0x3f);
  cdc_puts(b);
  snprintf(b, sizeof b, "uptime: %lu ms   build: " __DATE__ " " __TIME__ "\r\n", ms);
  cdc_puts(b);
}

static void handle_line(char *l) {
  if (!strcmp(l, "info")) cmd_info();
  else if (!strcmp(l, "reboot")) {
    cdc_puts("reboot -> bootloader\r\n");
    for (uint32_t t = ms + 50; ms < t;) tud_task();
    NVIC_SystemReset();
  } else if (*l) {
    cdc_puts("eco: ");
    cdc_puts(l);
    cdc_puts("\r\n");
  }
  cdc_puts("SAROO> ");
}

int main(void) {
  usb_hw_init();

  SysTick->LOAD = SystemCoreClock / 1000 - 1;
  SysTick->VAL = 0;
  SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_TICKINT_Msk | SysTick_CTRL_ENABLE_Msk;
  __enable_irq();

  tusb_init();

  char line[64];
  size_t len = 0;
  int greeted = 0;
  uint32_t next_blink = 0;
  int led_on = 0;

  for (;;) {
    tud_task();

    // LED: fast blink = waiting for host, slow blink = enumerated
    if (ms >= next_blink) {
      led_on ^= 1;
      led(led_on);
      next_blink = ms + (tud_mounted() ? 1000 : 125);
    }

    if (!tud_cdc_connected()) {
      greeted = 0;
      continue;
    }
    if (!greeted) {
      greeted = 1;
      cdc_puts("\r\n*** SAROO USB OK (saroo-net fw-usbtest) ***\r\n");
      cmd_info();
      cdc_puts("comandos: info, reboot\r\nSAROO> ");
    }
    while (tud_cdc_available()) {
      char c = (char)tud_cdc_read_char();
      if (c == '\r' || c == '\n') {
        cdc_puts("\r\n");
        line[len] = 0;
        handle_line(line);
        len = 0;
      } else if ((c == 0x7f || c == 0x08) && len) {
        len--;
        cdc_puts("\b \b");
      } else if (c >= 0x20 && len < sizeof line - 1) {
        line[len++] = c;
        tud_cdc_write_char(c);
        tud_cdc_write_flush();
      }
    }
  }
}
