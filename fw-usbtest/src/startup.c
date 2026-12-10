// Minimal startup for an app the SAROO bootloader loads into ITCM at 0x00000000.
// The bootloader set MSP from our vector[0] and jumped to vector[1] from inside its RTX thread,
// with its SysTick/IRQs possibly still live: quiesce them before anything else.
#include <stdint.h>
#include "stm32h7xx.h"

extern uint32_t _sbss, _ebss, _estack;
int main(void);

void Default_Handler(void) {
  for (;;) {
    GPIOC->ODR ^= (1u << 13);  // panic: LED flickers fast forever
    for (volatile int i = 0; i < 2000000; i++) {}
  }
}

void Reset_Handler(void) {
  __disable_irq();
  SysTick->CTRL = 0;
  for (int i = 0; i < 8; i++) {
    NVIC->ICER[i] = 0xffffffff;
    NVIC->ICPR[i] = 0xffffffff;
  }
  SCB->ICSR = SCB_ICSR_PENDSTCLR_Msk | SCB_ICSR_PENDSVCLR_Msk;
  __set_BASEPRI(0);
  SCB->VTOR = 0x00000000;  // our table, ITCM
  __DSB();
  __ISB();

  // .data lives in ITCM with its image (loaded as-is by the bootloader): nothing to copy
  for (uint32_t *p = &_sbss; p < &_ebss;) *p++ = 0;

  main();
  for (;;) {}
}

#define W __attribute__((weak, alias("Default_Handler")))
void NMI_Handler(void) W;
void HardFault_Handler(void) W;
void MemManage_Handler(void) W;
void BusFault_Handler(void) W;
void UsageFault_Handler(void) W;
void SVC_Handler(void) W;
void DebugMon_Handler(void) W;
void PendSV_Handler(void) W;
void SysTick_Handler(void) W;
void OTG_FS_IRQHandler(void) W;

typedef void (*vec_t)(void);
__attribute__((section(".isr_vector"), used)) const vec_t vectors[16 + 150] = {
    [0] = (vec_t)&_estack,
    [1] = Reset_Handler,
    [2] = NMI_Handler,
    [3] = HardFault_Handler,
    [4] = MemManage_Handler,
    [5] = BusFault_Handler,
    [6] = UsageFault_Handler,
    [11] = SVC_Handler,
    [12] = DebugMon_Handler,
    [14] = PendSV_Handler,
    [15] = SysTick_Handler,
    [16 + OTG_FS_IRQn] = OTG_FS_IRQHandler,
};
