# Pi5 68K JIT acceptance and next risks

## Local 68K instruction smoke — verified under QEMU AArch64 BE

`make -C pi5/jit/tests -f Makefile.moveq test`

This test **compiles and invokes the real Emu68 1.119**
`src/M68k_MOVE.c:EMIT_moveq` from the AGA-patched Emu68 source, then executes
its emitted AArch64 bytes under `qemu-aarch64_be`.

Passed:
- 0x7005: `MOVEQ #5,D0` -> 5
- 0x70FF: `MOVEQ #-1,D0` -> -1
- 0x7000: `MOVEQ #0,D0` -> 0

The test deliberately stubs `M68K_GetSRMask` to return zero (status flags
untested), substitutes a test-only opcode cache read and D-register map,
and supplies test-only PC/exception helpers. The generated 68K opcode body
is NOT mocked. This is a focused translator-output execution test, not the
Emu68 scheduler, a fully modeled 68K or any Pi5 hardware result.

The full 68K JIT static library is separately compiled via
`make -j4 -C pi5/jit verify`. Full code cache/map invalidation semantics,
endianness transition, interrupt/exception entry and MMIO exit remain
unresolved for the standalone Pi5 kernel.

The next acceptance test should exercise `M68K_GetSRMask`,
`M68K_GetTranslationUnit`, register state persistence and block
exits, with actual processor memory maps and coherency epochs.
