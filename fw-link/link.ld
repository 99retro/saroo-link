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
  /* 0x3800b000..0x3800b00f are the breadcrumbs: hook.S, which is in the stock app's patch and so not ours to move
     with every build, writes them, and link.c counts its interrupts there. Nothing else may live there: a file
     buffer that did (14/12/2026, when the module grew up to it) had two bytes in every 4096 changed under it.
     The thread's stack goes below them, everything else above; a module grown past them fails to link here
     (sections that overlap): then put less in front. */
  .stack (NOLOAD) : { *(.bss.stack.*) } > D3
  .bss 0x3800b010 (NOLOAD) : {
    _sbss = .;
    *(.bss*) *(COMMON)
    . = ALIGN(4); _ebss = .;
  } > D3
  ASSERT(_ebss <= _estack - 8192 - 2048, "no room left for the two stacks at the top")
  end = _ebss; /* for newlib sbrk (unused) */
}
