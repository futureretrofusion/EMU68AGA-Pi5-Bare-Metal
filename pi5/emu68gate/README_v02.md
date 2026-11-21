# Pi5 native Emu68 BE JIT: v0.2 diagnostic

Physical v0.1 screen reported FAIL 6 / FAIL NATIVE EMU68 JIT GATE.
The digit 6 is the last HDMI checkpoint, NOT necessarily a return code.
The v0.1 gate prints EMU68 BE RETURN and EMU68 DIAG ERR immediately
before FAIL; these values pinpoint the failed check. An explicit FAIL
implies that the code returned to the little-endian HDMI frontend.

V0.2 preserves the genuine Emu68 AGA 1.119 ARM64 big-endian translator.
No E-UAE CPU instruction interpreter, ROM or ADF is included. It retains
the big-endian MMU page tables and separate JIT RW/NX and RO/X aliases.
It adds independently named on-screen values:
  EMU68 PHASE: last completed phase 1..11
  EMU68 MMU SUBCODE: exact mapping/endianness setup issue
  EMU68 68K OPCODES and ARM OPCODES: native translation sizes
  EMU68 UNSUPPORTED CALLS: reached unexpected test-only donor stubs
  EMU68 EXACT ERROR: actual return reason
  EMU68 GUEST D0 / D1 / PC / SR / INSN COUNT: execution output

Exact returns:
  0        PASS only with full signature
  2        BE data-endian probe failed
  21..28   BE MMU setup, descriptor or report buffer
  31       RW/RX JIT alias init
  32       No native Emu68 translation returned
  33       D0/D1 execution incorrect
  34       Translation CRC mismatch
  35       Unexpected test-only service call
  36       68K translation length not four
  37       Native ARM instruction count zero
  38       Emitted code has wrong executable alias
  39       JIT D/I cache sync or publish failure
  40       68K PC or instruction commit count mismatch
  41       SR/CCR flags mismatch
  0xE1     Little-endian MMU was still enabled at entry

Phase 1 starts BE; 2 verifies BE; 3 BE MMU enabled;
4 state cleared; 5 JIT aliases initialized; 6 source written;
7 translator returned; 8 translation metadata accepted;
9 native ARM code executed; 10 CRC passed; 11 fully passed.

Build locally:
  make -C pi5/emu68gate -f Makefile.v02 check
  make -j4 -C pi5/jit test

Image:
  pi5/emu68gate/build02/frf-pi5-emu68-gate-v02.img

This is diagnostic instrumentation, not a proven hardware fix.
The original v0.1 image and SD boot state must be preserved.
Only replace on positively identified card UUID 54C5-87DF after
protecting prior Pi4 card backups and checking FAT32 free space.
The user must return the SD card to the Linux PC first.
No Pi3 or Pi4 development sources may be modified.
