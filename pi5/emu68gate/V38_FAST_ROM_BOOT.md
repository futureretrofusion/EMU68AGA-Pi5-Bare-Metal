# Pi 5 v0.38 performance and ROM mapping repair

Hardware v0.37: PC F800E8, INSN 0006B000, 428 1024-dispatch slices,
427 virtual AGA frames, 0x58=88s, D1 FFFF0022, D2 0, A0 FFFFF78,
SCTLR 33D00801 (MMU M=1, C=0, I=0).

v38 changes:
- Enable C/I only on persistent BE entry with byte 126=0x35.
  - Preserve page mapping attributes, WXN and split RO+X/RW+XN JIT aliases.
  - I-cache invalidate before SCTLR change. Existing JIT alias sync DC CVAU/IC IVAU is unchanged.
- Provide open-bus read-only mappings for unpopulated E/F ROM pages,
  including F00000, which Kickstart probes after checksum.
- Map only DA8000 4KiB Gayle reset latch shadow in the existing Dxxxx
  ROM/MMIO L3 mapping. This is exploratory, not complete Gayle emulation.
- Repair native BE exception return: save LE trampoline's x19/stack
  pointer BEFORE Emu68 fixed-register core changes it, restore
  before returning to LE, and print ESR, FAR, ELR, SPSR, SCTLR in LE.
- Show last-phase CPU, AGA and VIDEO microseconds on BE HDMI, on same
  six-row diagnostic overlay as v0.37.
- Preserve single-instruction JIT cap and 1024-dispatch service budget.
- Does not modify Pi 3/4 source or private ROM/ADF.
- Build and inherited QEMU tests do not certify hardware Kickstart boot.
- SD card can only be updated when its UUID 54C5-87DF is present.
