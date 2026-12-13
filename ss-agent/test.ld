ENTRY(_start)
PHDRS { stock PT_LOAD FLAGS(7); agent PT_LOAD FLAGS(7); test PT_LOAD FLAGS(7); bios PT_LOAD FLAGS(7); }
SECTIONS {
  .stock 0x02006000 : { . = 0x5b8; *(.run_cheat) . = 0x5d8; *(.cheat_patch) . = 0x13cc; *(.patch_game) . = 0x1131c; *(.cheat_addres) } :stock
  .agent 0x02f00000 : { agent_t.o(.text) . = 0x3000; } :agent
  .test 0x03000000 : { *(.test) *(.data) } :test
  .bios 0x06000300 : { *(.bios) } :bios
}
