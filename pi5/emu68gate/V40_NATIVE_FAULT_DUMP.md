# Pi5 v0.40 native Emu68 fault capture (NOT yet on hardware)

Hardware v39 reported ESR=96000047 (EC 0x25, DFSC 7 L3 translation fault,
WnR=1), FAR=00BFA001, ELR low32=20002308, SCTLR=33D01805.
68K A0 and D1 showed Kickstart checksum still in progress. Legitimate
checksum accesses ROM; a guest write to BFA001 is unexpected.
Do NOT mask by adding fake CIA pages until reason for write is established.

- v40 copies v39 entirely, with 4096 dispatch quantum, cache policy,
  JIT depth, IRQ/AGA, ROM maps all unchanged.
- BE exception handler captures full 64-bit ELR/FAR/ESR/SPSR/SCTLR and
  native ARM x0..x7 and x19..x29. It does not read arbitrary FAR.
- LE HDMI failure path displays all captured fields sequentially using
  existing 64-bit hexadecimal console.
- be_result enlarged 128->384 bytes, 64-byte aligned within its
  original one-page BE MMU result mapping.
- The 32-bit BE error fields remain for compatibility.
- The hardware result of this build is unverified.
