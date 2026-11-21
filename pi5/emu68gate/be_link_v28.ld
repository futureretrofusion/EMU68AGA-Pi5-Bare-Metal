OUTPUT_FORMAT("elf64-bigaarch64")
OUTPUT_ARCH(aarch64)
ENTRY(be_payload_entry)
PHDRS { text PT_LOAD FLAGS(5); data PT_LOAD FLAGS(6); }
SECTIONS {
  . = 0x00400000;
  __be_start = .;
  .text : ALIGN(4096) {
    KEEP(*(.text.be_boot))
    KEEP(*(.text.be_entry))
    KEEP(*(.text.be_vectors))
    *(.text .text.*)
    . = ALIGN(4096);
    __be_text_end = .;
  } :text
  .rodata : ALIGN(4096) {
    *(.rodata .rodata.*)
    . = ALIGN(4096);
    __be_ro_end = .;
  } :text
  .data : ALIGN(4096) {
    *(.data .data.*)
    . = ALIGN(4096);
  } :data
  .bss (NOLOAD) : ALIGN(4096) {
    __be_bss_start = .;
    *(.bss .bss.* COMMON)
    . = ALIGN(4096);
    . += 0x4000;
    __be_stack_top = .;
    __be_end = .;
  } :data
  /DISCARD/ : { *(.note*) *(.comment) *(.eh_frame*) *(.gnu*) }
}
ASSERT(__be_end < 0x00c00000,"Emu68 BE payload exceeds isolated 8MiB map")
