OUTPUT_ARCH(aarch64)
ENTRY(_start)
PHDRS { text PT_LOAD FLAGS(5); data PT_LOAD FLAGS(6); }
SECTIONS {
  /* Explicitly matched by Pi5-only config.txt kernel_address=0x80000 */
  . = 0x80000;
  __image_start = .;
  .text : ALIGN(4096) {
    __text_start = .;
    KEEP(*(.text.boot))
    *(.text .text.*)
    KEEP(*(.vectors))
    . = ALIGN(4096);
    __text_end = .;
  } :text
  .rodata : ALIGN(4096) {
    __rodata_start = .;
    *(.rodata .rodata.*)
    . = ALIGN(4096);
    __rodata_end = .;
  } :text
  .data : ALIGN(4096) {
    __data_start = .;
    *(.data .data.*)
    . = ALIGN(4096);
    __data_end = .;
  } :data
  .bss (NOLOAD) : ALIGN(4096) {
    __bss_start = .;
    *(.bss .bss.* COMMON)
    . = ALIGN(4096);
    __bss_end = .;
  } :data
  . = ALIGN(4096);
  __stack_bottom = .;
  . += 0x4000;
  __stack_top = .;
  . = ALIGN(4096);
  __image_end = .;
  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.gnu*) }
}
ASSERT(__image_end < 0x200000, "Pi5 early MMU image exceeds low 2MiB test map")
