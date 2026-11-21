# Pi5 Emu68 + PiStormAGA 1.119 v0.8 EXPERIMENTAL runtime
The verified v0.7 STEP9 remains preserved as a separate image.
v0.8 does NOT stop after the first ROM instruction. Original genuine Emu68
JIT is driven with full D0-D7/A0-A7/PC/SR/insn context retained over CPU
slices. The LE boot frontend calls back into BE after each slice, so the
program remains in live execution rather than ending at STEP9.

This is a NEW EXPERIMENTAL hardware boot candidate, not confirmed to reach
Kickstart GUI. The MMIO shadow bridge is incomplete: writes matching the
previous read value may not be captured, CIA timers and exception delivery
remain unfinished; therefore an early real ROM fault is possible.
The 68K PC and retired instruction count are reported on HDMI and UART.
No E-UAE interpreter, no fake ROM boot display. v0.7 is recoverable via
config.txt kernel=frf-pi5-emu68-sysinfo-v07.img.
Only FAT boot partition should change, preserving ext4 second partition.
