# Portable AGA 1.119 core validation

Host regression test: `make -C pi5/coretest test`.
ARM64 cross-object build: `make -C pi5/coretest arm64`.

The native host smoke test covers PAL and NTSC frame stepping,
framebuffer pointer validity, tone LUT, chipset lifecycle and ADF
insert/eject/size checks. It does not boot a disk image.

ARM64 target creates `pi5/coretest/build/arm64/libaga119.a` from
all portable core files with `-DAGA_PISTORM`, but does not link a
Pi5 kernel, satisfy allocator/libc symbols, or run on ARM64 hardware.

Neither result establishes Pi5 hardware compatibility.
