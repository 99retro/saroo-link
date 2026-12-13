ENTRY(_start)
PHDRS { popup PT_LOAD FLAGS(7); test PT_LOAD FLAGS(7); vram PT_LOAD FLAGS(6); fb PT_LOAD FLAGS(6); regs PT_LOAD FLAGS(6); vdp2 PT_LOAD FLAGS(6); }
SECTIONS {
  .popup 0x02f10000 : { popup_t.o(.text) } :popup
  .test 0x03000000 : { *(.test) *(.data) } :test
  .vram 0x25c00000 : { . = 0x80000; } :vram
  .fb 0x25c80000 : { . = 0x10000; } :fb
  .regs 0x25d00000 : { . = 0x20; } :regs
  .vdp2 0x25f80000 : { . = 0x100; } :vdp2
}
