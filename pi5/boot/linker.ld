OUTPUT_ARCH(aarch64)
ENTRY(_start)
PHDRS {
  text PT_LOAD FLAGS(5);
  data PT_LOAD FLAGS(6);
}
SECTIONS
{
  . = 0x80000;
  __image_start = .;
  .text : ALIGN(16) {
    KEEP(*(.text.boot))
    *(.text .text.*)
  } :text
  .rodata : ALIGN(16) { *(.rodata .rodata.*) } :text
  . = ALIGN(0x1000);
  .data : ALIGN(16) { *(.data .data.*) } :data
  .bss (NOLOAD) : ALIGN(16) {
    __bss_start = .;
    *(.bss .bss.* COMMON)
    . = ALIGN(8);
    __bss_end = .;
  } :data
  . = ALIGN(16);
  __stack_bottom = .;
  . += 0x4000;
  __stack_top = .;
  __image_end = .;
  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.gnu*) }
}
ASSERT(__image_end < 0x200000, "Pi5 early boot image exceeds reserved range")
