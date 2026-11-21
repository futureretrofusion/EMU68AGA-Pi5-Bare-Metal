# Pi5 native Emu68 v0.3 cache-coherency repair

Physical v0.2 screenshot showed BE RETURN=0, PHASE=2, MMU SUBCODE=0,
EXACT ERROR=0, and all post-MMU translation/guest result fields zero.
The original code switched off the MMU without cleaning cacheable
BE-written result data to physical RAM. Success or failure of the
genuine Emu68 JIT was therefore not observable.

v0.3:
- Clean/invalidate 64-byte result region using CTR_EL0 cache-line size
  and DC CIVAC while BE MMU is enabled
- DSB SY to Point of Coherency
- Clear SCTLR_EL1.M, C and I prior to MMU-off LE return
- Preserve genuine Emu68 1.119 translator and W^X JIT aliases
- Keep all BE phase, error, guest register and opcode count diagnostics
- Add visible completion marker ASCII P on success

Actual hardware acceptance: BE RETURN=0, PHASE=11, guest D0=6, D1=9,
PC=0x10010008, translated 68K instructions=4, native ARM count>0,
guest instruction count=4, completion marker=0x50 and green STEP 9.

Commands:
    make -j4 -C pi5/jit test
    make -C pi5/emu68gate -f Makefile.v03 check

Static compilation and genuine Emu68 BE QEMU tests pass. A Pi5
physical run is still required; this is not a Kickstart/ADF boot.
No E-UAE, no copied ROM/ADF media. Pi3/Pi4 sources and boot media
untouched. The card is presently in Pi5, not connected to Studio PC.
