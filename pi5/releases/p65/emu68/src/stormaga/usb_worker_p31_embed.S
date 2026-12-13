/* P31 original RP1/xHCI little-endian worker, physically separate CPU1. */
.section .rodata.frf_usb_worker_p31,"a",@progbits
.balign 16
.global frf_usb_worker_blob_p31
frf_usb_worker_blob_p31:
.incbin "/home/fff2025/Documents/Amiga/AGA-PISTORM-Pi5-dev/pi5/emu68_upstream_stormaga/src/stormaga/usb_worker_p31_le.bin"
.global frf_usb_worker_blob_end_p31
frf_usb_worker_blob_end_p31:
