/* SPDX-License-Identifier: MIT
 * BE binary is ELF-linked to PA 0x400000. Embedded exact bytes + zeroed BSS.
 * Little-endian firmware loads a single flat image at PA 0x80000.
 */
.section .be_payload,"a",%progbits
.balign 4096
.global __emu68_pi5_be_binary
__emu68_pi5_be_binary:
.incbin "dev_sdlog/buildfix/emu68_be_v83_exception_low_payload.bin"
.global __emu68_pi5_be_binary_end
__emu68_pi5_be_binary_end:
