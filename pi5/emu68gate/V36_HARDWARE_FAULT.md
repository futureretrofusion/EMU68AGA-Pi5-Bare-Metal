# Pi5 ELR 0x818B0: v0.35 actual exception

Exact LE image: build35/emu68_pi5_gate_v35.elf at 0x818B0:
  LDUR X1, [X0,#12]

This is an unaligned 64-bit access to the physical framebuffer
descriptor (width+height combined) in pi5_hw_main, before the
permanent BE Emu68 call. MMU-off Pi5 memory can fault on an
unaligned access.

v0.36 mitigation:
- LE compiler -mstrict-align (all little-endian bootstrap objects)
- Explicit volatile framebuffer member reads to prevent coalescing
- Dedicated disassembly assertion after compilation

Not proof of Kickstart boot. Verify actual hardware fault ESR/FAR,
then native BE progress. v0.35 preserved for bisect.
