# Pi5 bare-metal Emu68AGA v0.39

Source checksum verified independently from private ROM locally (no bytes shared):
Expected D5 after 131072-34 ROM longs = C17DFF84,
actual v37 HDMI D5 = C17DFF84, all words checksum = FFFFFFFF.

v0.39 is a controlled CPU budget experiment on top of v0.38:
- Increase native dispatcher quantum 1024 -> 4096, with translation depth still 1.
- No additional BE MMU/cache, chipset, USB or ROM mapping changes.
- Retain cycle-based PAL scanline scheduler and v38 PC/INS/AGA/SCT/
  CPU/AGA/VID HDMI perf overlay.
- If continuous BE native execution returns an ARM exception 0xEE,
  the LE HDMI prints ESR_EL1, FAR_EL1, ELR_EL1, SPSR_EL1 and SCTLR_EL1
  rather than the old generic continuous-return failure.
- Preserves physical disk private ROM and ADF.
- Physical Pi5 kickstart disk screen remains unverified.

The Pi5 card was reinserted after v38 but had no active SD logger;
hardware outcome of v38 is unknown unless user supplies HDMI values.
