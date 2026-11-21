# FRF Pi 5 native Emu68 AGA v0.41 — single-variable test

Starting from v0.40 fault-capture kernel, v0.41 changes ONLY
JIT code publication policy by adding a local IC IALLU plus
DSB ISH and ISB after the standard DC CVAU(writer) /
IC IVAU(executable) sequence. BE guest context, all 68K opcode
translation, JIT depth (1), dispatch quantum (4096), ROM mappings,
display and chipset behavior are unchanged. LE banner names v0.41.

Hypothesis: after enabling I/D caches, stale instruction-cache
contents or alias-related invalidation causes unexpected store to
FAR=0xBFA001, v0.39 ESR 0x96000047, ELR low 0x20002308.
v0.40 captures full 64-bit exception and 68K PC/A0/D1/D5.

Physical evidence required: compare v0.40 against v0.41 on the
same verified Pi5 SD card. If v0.41 passes 0x2000 dispatches
without the fault, I-cache publication becomes stronger suspect.
If it fails identically, investigate BE MMU initial D-cache state,
register corruption, JIT store instruction disassembly and faults
in the missing MMIO map. Do not blindly map 0xBFA001.

IMPORTANT: Studio-Main reports /dev/sde 29.72GiB but partition
table declares 116.5GiB, including ext4 partition beyond end
of device. Do not write to this disk until its identity and
actual physical capacity are resolved.
