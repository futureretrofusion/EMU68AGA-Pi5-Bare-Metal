# Emu68 AGA 1.119 full-translation-unit QEMU acceptance

Run on the Linux studio machine:
```sh
make -j4 -C pi5/jit test
```

## Verified with QEMU AArch64 big-endian

- Actual `M68K_GetTranslationUnit` from the pinned, AGA 1.119-patched Emu68 donor; not an invented translator.
- Four 68K instructions (`MOVEQ`, `ADDQ`) execute as a translated block, retaining D0/D1, advancing the 68K PC by eight bytes and counting four instructions.
- Modifying the original source invalidates the existing unit by CRC; regenerated code returns the new expected result.
- Real Emu68 NZVC behavior: zero and negative results set Z/N; a MOVEQ-only block preserves X, while the ADDQ test checks the updated X behavior.
- Real `BRA.s +2` exits its translation unit and resumes at the second unit with preserved D0/D1, PC and instruction count, skipping the intervening instruction.
- Changing the branch displacement to `BRA.s +4` invalidates the stale block, recompiles it and verifies the new branch target.
- Changing `JIT_CONTROL` invalidates the previous unit.
- No unsupported runtime-stub callback was reached in the exercised paths.
- All earlier RW/RX executable-alias and cache synchronization tests pass.

## Boundaries

This is a **QEMU userspace test**, not a Pi 5 boot or physical hardware test.
The test supplies Linux mmap/memfd-based 1:1 68K RAM, dual-VA JIT arena,
test-only TLSF allocator, cache-read shims and syscall-based console.
It uses the genuine AGA 1.119 Emu68 opcode translator, translation-unit
cache and CRC logic; test shims are only for the missing hardware/runtime.

The donor Emu68 JIT assumes a fixed BE AArch64 execution alias; the Pi5
UART boot diagnostic is LE. `check_abi.py` deliberately blocks treating
these as directly link-compatible. No EL1 Pi5 MMU mappings, USB, SD, video,
audio, interrupt vectors, Kickstart or ADF boot are established.

The allocator used in this test never recycles JIT blocks. That is
**not** a substitute for validating freed block lifetime, eviction or
mapping-generation changes during real Pi5 operation.

## Next

Build a BE AArch64 freestanding entry and MMU mapping prototype, connect
the executable-address resolver to a non-hardcoded backend, then test
MMIO-induced block exits and safe cache invalidation on mapping changes.
