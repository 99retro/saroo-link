@ Hook grafted onto the STOCK mcuapp.bin v0.9 (sha256 5dc0f912...), in the free tail of ITCM (0xf440+).
@ main_task's "bl saturn_config" is redirected here: after the SD card is mounted we load /SAROO/mculink.bin
@ into D3 SRAM with the stock app's own FatFs, start it, then carry on into saturn_config as if nothing happened.
@ No module on the card and none preloaded over USB = the stock firmware runs untouched.
@ The .org lines only pin the stock addresses so "bl" encodes right; tools/saroo.py keeps two byte ranges of the
@ output: the patched call at 0x8616 and everything from 0xf440 on.
.syntax unified
.cpu cortex-m7
.thumb

.org 0x3874
.thumb_func
f_close:
.org 0x3b14
.thumb_func
f_open:
.org 0x3e5c
.thumb_func
f_read:

.org 0x8616
  bl hook                     @ was: bl saturn_config

.org 0xadb8
.thumb_func
saturn_config:

.org 0xf440
.thumb_func
hook:
  push {r4, r5, lr}
  sub sp, #0x84               @ rv at sp, FIL at sp+4 (stock FatFs is FF_FS_TINY: FIL is well under 0x80 bytes)
  movw r5, #0xb000            @ r5 = 0x3800b000: breadcrumbs in D3 SRAM, which survives a reset
  movt r5, #0x3800
  movs r0, #1
  str r0, [r5]                @ crumb 0 = 1: hook entered
  mov.w r4, #0x38000000       @ module base (D3 SRAM, unused by the stock app)
  ldr r0, [r4, #12]           @ module preloaded over USB? the host tool arms this word, one shot (bench work)
  ldr r1, =0xb007b007
  cmp r0, r1
  beq check
  add r0, sp, #4
  adr r1, path
  movs r2, #1                 @ FA_READ
  bl f_open
  str r0, [r5, #4]            @ crumb 1 = f_open result (0 = module file found on the card)
  cbnz r0, done
  add r0, sp, #4
  mov r1, r4
  mov.w r2, #0x10000
  mov r3, sp
  bl f_read
  add r0, sp, #4
  bl f_close
check:
  ldr r0, [r4]
  ldr r1, =0x4b4e4c53         @ "SLNK"
  cmp r0, r1
  bne done
  movs r0, #0
  str r0, [r4, #12]
  movs r0, #2
  str r0, [r5]                @ crumb 0 = 2: calling the module
  ldr r0, [r4, #4]
  blx r0                      @ link_init: brings USB up and returns
  movs r0, #3
  str r0, [r5]                @ crumb 0 = 3: module returned
done:
  add sp, #0x84
  pop {r4, r5, lr}
  b.w saturn_config
.balign 4
path: .asciz "/SAROO/mculink.bin"
.balign 4
.ltorg
.word 0, 0                    @ padding
