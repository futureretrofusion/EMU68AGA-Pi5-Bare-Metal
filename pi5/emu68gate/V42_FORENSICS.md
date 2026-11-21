# v0.42: exactly diagnose native JIT MMIO fault (not a fix)
1. Actual user ROM CRC32 = 0x9c3ccd2e. Physical ROM F8: 0x01081000.
2. At guest PC F8015C, ROM instructions: CLR.B $BFA001, CLR.B $BFA201,
   CLR.B $BFE001, MOVE.B #$03,$BFE201.
3. The FAR=BFA001 is therefore **not address corruption**.
4. Native v41 failed at ELR=0x1020002308, PC=F8015C, ESR=0x96000047.
5. This build preserves full x0-x30, SP and exact AArch64 opcode words
   from JIT *physical* backing with bounded offsets, and 16 ROM words,
   before displaying the diagnostics. No MMIO handler changes.
6. Result is a 1024-byte 4096-aligned buffer, still within one BE MMU
   report PTE. UART gets all original GPRs, nine JIT words, 16 ROM words;
   HDMI gets current JIT word, register number/value, and first 68K words.
7. SD logging remains DISABLED in the persistent runtime. No claims about
   disk logging or successful physical Kickstart boot.
8. On next version, implement semantics of BFA/BFE accesses only after
   decoding the actual AArch64 store (including size, source, base).
