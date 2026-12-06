ENTRY(Reset_Handler)
MEMORY
{
  /* STM32G030K6T6 has 32 KiB Flash (0x08000000..0x08007FFF).
   * Reserve last 2 KiB page (Page 15, 0x08007800..0x08007FFF) for SC_NVM. */
  FLASH (rx) : ORIGIN = 0x08000000, LENGTH = 30K
  RAM (xrw)  : ORIGIN = 0x20000000, LENGTH = 8K
}
_estack = ORIGIN(RAM) + LENGTH(RAM);
_Min_Stack_Size = 1536;
SECTIONS
{
  .isr_vector : { . = ALIGN(4); KEEP(*(.isr_vector)) . = ALIGN(4); } > FLASH
  .text : {
    . = ALIGN(4);
    *(.text .text.*) *(.rodata .rodata.*)
    KEEP(*(.init)) KEEP(*(.fini))
    . = ALIGN(4); _etext = .;
  } > FLASH
  .ARM.extab : { *(.ARM.extab* .gnu.linkonce.armextab.*) } > FLASH
  .ARM.exidx : {
    __exidx_start = .; *(.ARM.exidx*) __exidx_end = .;
  } > FLASH
  .preinit_array : {
    PROVIDE_HIDDEN(__preinit_array_start = .); KEEP(*(.preinit_array*)) PROVIDE_HIDDEN(__preinit_array_end = .);
  } > FLASH
  .init_array : {
    PROVIDE_HIDDEN(__init_array_start = .); KEEP(*(SORT(.init_array.*))) KEEP(*(.init_array*)) PROVIDE_HIDDEN(__init_array_end = .);
  } > FLASH
  .fini_array : {
    PROVIDE_HIDDEN(__fini_array_start = .); KEEP(*(SORT(.fini_array.*))) KEEP(*(.fini_array*)) PROVIDE_HIDDEN(__fini_array_end = .);
  } > FLASH
  _sidata = LOADADDR(.data);
  .data : {
    . = ALIGN(4); _sdata = .; *(.data .data.*) . = ALIGN(4); _edata = .;
  } > RAM AT> FLASH
  .bss (NOLOAD) : {
    . = ALIGN(4); _sbss = .; *(.bss .bss.*) *(COMMON) . = ALIGN(4); _ebss = .;
  } > RAM
  .stack_reserve (NOLOAD) : {
    . = ALIGN(8); _end = .; end = .; . = . + _Min_Stack_Size; . = ALIGN(8);
  } > RAM
  /DISCARD/ : { *(.note.GNU-stack) *(.comment) }
  ASSERT(_ebss + _Min_Stack_Size <= _estack, "RAM plus reserved stack exceeds 8KiB")
}
