/* Image is copied raw to ITCM 0x00000000 by the SAROO bootloader (max 64 KB). */
MEMORY {
  ITCM (rwx) : ORIGIN = 0x00000000, LENGTH = 64K
  DTCM (rw)  : ORIGIN = 0x20000000, LENGTH = 128K
}
_estack = ORIGIN(DTCM) + LENGTH(DTCM);

SECTIONS {
  .text : {
    KEEP(*(.isr_vector))
    *(.text*) *(.rodata*)
    KEEP(*(.init)) KEEP(*(.fini))
    . = ALIGN(4);
  } > ITCM
  .ARM.exidx : { *(.ARM.exidx*) } > ITCM
  .data : { . = ALIGN(4); *(.data*) . = ALIGN(4); } > ITCM
  .bss (NOLOAD) : {
    . = ALIGN(4); _sbss = .;
    *(.bss*) *(COMMON)
    . = ALIGN(4); _ebss = .;
  } > DTCM
  end = _ebss; /* for newlib sbrk (unused) */
}
