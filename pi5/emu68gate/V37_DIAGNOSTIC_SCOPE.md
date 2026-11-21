# FRF Pi5 v0.37 instrumentation only

- Adds 6-row HDMI overlay of PC, instructions, AGA frames; elapsed seconds (CNTVCT/CNTFRQ); native dispatcher iterations; CPU scheduling slices; D1, D2, D5; A0, SR, SCTLR_EL1; last translated block PC, mt_M68kInsnCnt, budget (1024); most recent return reason, raw CNTVCT low32 and allocated JIT bytes.
- Display values are hexadecimal, including seconds and budget.
- Native dispatch instrumentation is in ExecutionLoop_pi5_v37.c with an increment per dispatcher iteration, not per CPU quantum.
- Counter state.INSN_COUNT is Emu68's emitted instruction counter, not dispatched units.
- The overlay is drawn on the BE cooperative host core. If native ARMCode never returns, the overlay cannot continue updating. It is not a watchdog independent of the CPU.
- The BE MMU/SCTLR, cache policy, USB, chipset, JIT translation depth, and AGA scheduler are unchanged from v0.36.
- The Pi5 SD card is not attached; this candidate is NOT deployed or physically tested.
