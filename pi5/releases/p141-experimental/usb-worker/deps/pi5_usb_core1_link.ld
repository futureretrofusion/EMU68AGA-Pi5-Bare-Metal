OUTPUT_ARCH(aarch64)
ENTRY(pi5_usb_native_core1_entry_v137)
PHDRS { code PT_LOAD FLAGS(5); data PT_LOAD FLAGS(6); }
SECTIONS {
  . = 0x02200000;
  __frf_usb_image_begin = .;
  .text : ALIGN(4096) { *(.text .text.*) } :code
  .rodata : ALIGN(4096) { *(.rodata .rodata.*) } :code
  .data : ALIGN(4096) { *(.data .data.*) } :data
  .bss (NOLOAD) : ALIGN(4096) {
    __frf_usb_bss_begin = .;
    *(.bss .bss.* COMMON)
    . = ALIGN(4096);
    __frf_usb_bss_end = .;
  } :data
  __frf_usb_image_end = .;
  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.gnu*) }
}
ASSERT(__frf_usb_image_end <= 0x02500000, "USB worker exceeds 3MiB reserved binary and BSS area")
ASSERT(__frf_usb_bss_begin >= 0x02200000,"Invalid USB BSS range")
