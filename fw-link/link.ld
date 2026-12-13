/* Link module: lives in D3 SRAM (0x38000000, 64 KB), which the stock mcuapp.bin never touches.
   Code, data, bss and its own stack all sit here; the stock app keeps ITCM/DTCM/AXI/D2 to itself. */
MEMORY { D3 (rwx) : ORIGIN = 0x38000000, LENGTH = 64K }
_estack = ORIGIN(D3) + LENGTH(D3);

SECTIONS {
  .text : {
    KEEP(*(.header))
    *(.text*) *(.rodata*)
    KEEP(*(.init)) KEEP(*(.fini))
    . = ALIGN(4);
  } > D3
  .ARM.exidx : { *(.ARM.exidx*) } > D3
  .data : { . = ALIGN(4); *(.data*) . = ALIGN(4); } > D3
  .bss (NOLOAD) : {
    . = ALIGN(4); _sbss = .;
    *(.bss*) *(COMMON)
    . = ALIGN(4); _ebss = .;
  } > D3
  end = _ebss; /* for newlib sbrk (unused) */
}
