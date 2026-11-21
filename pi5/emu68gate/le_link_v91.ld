OUTPUT_ARCH(aarch64)
ENTRY(_start)
PHDRS { text PT_LOAD FLAGS(5); data PT_LOAD FLAGS(6); }
SECTIONS {
    . = 0x80000;
  __image_start = .;
  .text : ALIGN(4096) {
    __text_start = .;
    KEEP(*(.text.boot))
    *(.text .text.*)
    KEEP(*(.vectors))
    . = ALIGN(4096);
  } :text
  .rodata : ALIGN(4096) {
    *(.rodata .rodata.*)
    . = ALIGN(4096);
  } :text
  . = 0x400000;
  .be_payload : ALIGN(4096) {
    __be_payload_start = .;
    KEEP(*(.be_payload))
    __be_payload_end = .;
    . = ALIGN(4096);
    __text_end = .;
  } :text
  /* v91: BE payload through BSS/stack ends at <0xB80000.
   * LE .data/.bss and exception report must never overlap it.
   * Linker stops build if the actual embedded payload becomes too large. */
  ASSERT(. < 0x00b80000,"v91 BE payload exceeds reserved LE separation")
  . = 0x00b80000;
  .data : ALIGN(4096) { *(.data .data.*) . = ALIGN(4096); } :data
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
ASSERT(__be_payload_start == 0x400000,"BE translator entry moved!")
ASSERT(__image_end < 0x00c00000,"v91 LE report/stack beyond BE MMU report window")
ASSERT(__bss_start >= 0x00b80000,"v91 LE data overlaps BE heap")
