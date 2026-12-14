ENTRY(_start)
PHDRS { pad PT_LOAD FLAGS(7); ctl PT_LOAD FLAGS(7); test PT_LOAD FLAGS(7); data PT_LOAD FLAGS(7); }
SECTIONS {
  .pad 0x020010e0 : { control_test.o(.pad) } :pad
  .ctl 0x02f20000 : { control_t.o(.text) } :ctl
  .test 0x03000000 : { control_test.o(.test) } :test
  .data 0x06063000 : { *(.data) } :data
}
