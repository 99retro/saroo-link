// SAROO USB test app.
// Loaded by the stock SAROO bootloader from /SAROO/mcuapp.bin into ITCM (0x00000000) and jumped to.
// The bootloader already set: clocks (CPU 400 MHz, AHB 200 MHz), HSI48 on, USB kernel clock = HSI48,
// PWR USB33DEN/USBREGEN, GPIOA PA10/11/12 = AF10 (OTG_FS), OTG2_FS clock enabled. PC13 = LED.
// Measured on a V1.37B (12/12/2026): with USBREGEN left on, D+ never rises (LQFP100 has no VDD50USB pin, the
// regulator has no input). Clearing it is what makes the port enumerate.
// Goal: enumerate as a USB CDC serial port on the host so we know the micro-USB works on this board.
#include <string.h>
#include <stdio.h>
#include "stm32h7xx.h"
#include "tusb.h"
#include "device/dcd.h"
#include "monitor.h"

extern uint32_t SystemCoreClock;

static volatile uint32_t ms;
static volatile int stage;  // 0 boot, 5 inside tusb_init, 4 tusb_init failed, 9 running
static volatile int saw_reset;

static volatile int lines_ok;  // D+/D- reach a host (see host_on_lines)

// LED (PC13, lit when LOW: D1 goes to 3V3) says where USB got to, in two ways.
// Polarity = the cable: mostly LIT with dark blinks = D+/D- reach a host; mostly DARK with lit flashes = they do not
// (charge-only cable or power-only port: nothing in this firmware can fix that).
// Count = N blinks every 3.5 s:
//   1 = USB supply ready, waiting for the host     2 = USB supply NOT ready
//   5 = bus reset seen, never configured    6 = tusb_init() failed      7 = stuck inside tusb_init()
//   1 s lit / 1 s dark = enumerated
// Calibration knob: while no bus reset is seen, main() flips the USB regulator every 10.5 s.
#define USB33_READY (PWR->CR3 & PWR_CR3_USB33RDY)
void SysTick_Handler(void) {
  ms++;
  int code = stage == 5 ? 7 : stage == 4 ? 6 : stage != 9 ? 0 : tud_mounted() ? -1 : saw_reset ? 5 :
             1 + !USB33_READY;
  uint32_t t = ms % 3500;
  int dark = code < 0 ? (ms / 1000) & 1 : (t < (uint32_t)code * 300 && t % 300 < 150);
  if (code >= 0 && !lines_ok) dark = !dark;
  GPIOC->BSRR = dark ? (1u << 13) : (1u << (13 + 16));
}
void OTG_FS_IRQHandler(void) { tud_int_handler(0); }

static void delay(uint32_t n) {
  for (uint32_t t = ms + n; ms < t;) {}
}

// Cable check, with the USB pull-up off: a host puts 15k pull-downs on D+ and D-, which beat our ~40k pull-ups.
// Both lines low with our pull-ups on = the data wires reach a host. Pull-down first so the Schmitt inputs start low.
static int host_on_lines(void) {
  uint32_t moder = GPIOA->MODER, pupdr = GPIOA->PUPDR;
  GPIOA->MODER = moder & ~(0xfu << 22);                   // PA11/PA12 plain inputs
  GPIOA->PUPDR = (pupdr & ~(0xfu << 22)) | (0xau << 22);  // pull-down
  delay(5);
  GPIOA->PUPDR = (pupdr & ~(0xfu << 22)) | (0x5u << 22);  // pull-up
  delay(20);
  int low = !(GPIOA->IDR & (3u << 11));
  GPIOA->PUPDR = pupdr;
  GPIOA->MODER = moder;
  return low;
}

void tud_event_hook_cb(uint8_t rhport, uint32_t eventid, bool in_isr) {
  (void)rhport, (void)in_isr;
  if (eventid == DCD_EVENT_BUS_RESET) saw_reset = 1;
}

// Copies r1 bytes from r0 to ITCM 0 and starts that image the way the bootloader does (MSP = [0], jump to [4],
// interrupts enabled: the stock app never enables them itself and RTX dies on its first SVC without them).
// Position independent: cmd_boot runs a copy of it from outside ITCM, since ITCM is what gets overwritten.
__attribute__((naked, noinline, aligned(4))) static void reloc(uint32_t src, uint32_t len) {
  (void)src, (void)len;
  __asm__("cpsid i\n movs r2,#0\n 1: ldr r3,[r0],#4\n str r3,[r2],#4\n subs r1,#4\n bgt 1b\n dsb\n isb\n"
          "movs r2,#0\n ldr r3,[r2]\n msr msp,r3\n ldr r3,[r2,#4]\n cpsie i\n bx r3\n");
}

// boot <src> <len> [1]: run another ITCM image that was staged in RAM with load (no SD card swap).
// With the 1, the USB regulator is switched back on first, which is the state the real bootloader hands over.
static void cmd_boot(uint32_t src, uint32_t n, int like_bootloader) {
  mon_puts("boot\r\n");
  delay(20);
  tud_disconnect();
  delay(30);
  __disable_irq();
  SysTick->CTRL = 0;
  for (int i = 0; i < 8; i++) NVIC->ICER[i] = 0xffffffff, NVIC->ICPR[i] = 0xffffffff;
  if (like_bootloader) PWR->CR3 |= PWR_CR3_USBREGEN;
  uint8_t *spot = (uint8_t *)0x2407ffc0;  // ponytail: fixed spot at the top of AXI SRAM, images must stay below it
  memcpy(spot, (void *)((uint32_t)reloc & ~1u), 64);
  ((void (*)(uint32_t, uint32_t))(spot + 1))(src, n);
}

uint32_t mon_ms(void) { return ms; }
void mon_pump(void) { tud_task(); }
void mon_info_more(void) { mon_puts(lines_ok ? "cable : data lines reach a host\r\n" : "cable : NO host on the data lines\r\n"); }

int mon_cmd(char *l) {
  uint32_t a, n, f = 0;
  if (sscanf(l, "boot %lx %lx %lu", &a, &n, &f) >= 2) cmd_boot(a, n, f);
  else if (sscanf(l, "go %lx", &a) == 1) ((void (*)(void))(a | 1))(), mon_puts("ret\r\n");
  else if (!strcmp(l, "reboot")) {
    mon_puts("reboot -> bootloader\r\n");
    for (uint32_t t = ms + 50; ms < t;) tud_task();
    NVIC_SystemReset();
  } else return 0;
  return 1;
}

int main(void) {
  SysTick->LOAD = SystemCoreClock / 1000 - 1;
  SysTick->VAL = 0;
  SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_TICKINT_Msk | SysTick_CTRL_ENABLE_Msk;
  __enable_irq();

  lines_ok = host_on_lines();
  mon_usb_hw_init();
  stage = 5;
  if (!tusb_init()) {
    stage = 4;
    for (;;) {}
  }
  tud_connect();
  stage = 9;

  uint32_t next_flip = ms + 10500;
  for (;;) {
    tud_task();
    mon_poll();

    // Calibration knob: no host has reset the bus yet, so try the other USB regulator setting (see LED codes)
    if (!saw_reset && ms >= next_flip) {
      tud_disconnect();
      PWR->CR3 ^= PWR_CR3_USBREGEN;
      delay(50);
      lines_ok = host_on_lines();
      tud_connect();
      next_flip = ms + 10500;
    }
  }
}
