# FRF Pi 5 - native Emu68 AGA 1.119 AArch64 BIG-ENDIAN JIT hardware gate.
# Does NOT link E-UAE CPUEMU_6 or touch Pi3/Pi4 sources.
CROSS ?= aarch64-linux-gnu-
CC := $(CROSS)gcc
OBJCOPY := $(CROSS)objcopy
READELF := $(CROSS)readelf
DONOR := ../../.donors/emu68-aga119
JIT_OBJS := $(filter-out ../jit/build/cache.o ../jit/build/ExecutionLoop.o,$(wildcard ../jit/build/*.o))
BEFLAGS := -O2 -g0 -mbig-endian -march=armv8-a+crc -std=gnu11 -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -fno-unwind-tables -fno-asynchronous-unwind-tables -ffunction-sections -fdata-sections -Wall -Wextra -I$(DONOR)/include -I../jit
LEFLAGS := -O2 -g0 -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -mgeneral-regs-only -march=armv8-a -std=gnu11 -Wall -Wextra -I../hwtest -I../boot
BELDFLAGS := -nostdlib -nostartfiles -static -no-pie -Wl,-EB -Wl,--build-id=none -Wl,--gc-sections -Wl,-T,be_link.ld -Wl,-Map,build/emu68_be.map
LELDFLAGS := -nostdlib -nostartfiles -static -no-pie -Wl,--build-id=none -Wl,-T,le_link.ld -Wl,-Map,build/emu68_pi5_gate.map
.PHONY: all check regression clean
all: build/frf-pi5-emu68-gate.img
build:
	mkdir -p build
build/emu68_be.elf: be_start.S be_payload.c be_link.ld ../jit/tests/full_unit_capture.S ../jit/tests/full_unit_stubs.c ../jit/jit_address.c ../jit/jit_sync.c $(DONOR)/src/md5.c $(JIT_OBJS) | build
	$(CC) $(BEFLAGS) be_start.S be_payload.c ../jit/tests/full_unit_capture.S ../jit/tests/full_unit_stubs.c ../jit/jit_address.c ../jit/jit_sync.c $(DONOR)/src/md5.c $(BELDFLAGS) $(JIT_OBJS) -o $@
build/emu68_be_payload.bin: build/emu68_be.elf pad_be_image.py
	$(OBJCOPY) -O binary $< build/emu68_be_unpadded.bin
	python3 pad_be_image.py build/emu68_be.elf build/emu68_be_unpadded.bin $@
build/le_start.o: ../hwtest/start.S | build
	$(CC) $(LEFLAGS) -c $< -o $@
build/le_main.o: le_main.c | build
	$(CC) $(LEFLAGS) -c $< -o $@
build/le_bridge.o: le_be_bridge.S | build
	$(CC) $(LEFLAGS) -c $< -o $@
build/le_embed.o: embed.S build/emu68_be_payload.bin | build
	$(CC) $(LEFLAGS) -c $< -o $@
build/le_display.o: display_emu68.c ../hwtest/display.h | build
	$(CC) $(LEFLAGS) -c $< -o $@
build/le_runtime.o: ../hwtest/runtime.c | build
	$(CC) $(LEFLAGS) -c $< -o $@
build/le_uart.o: ../boot/uart.c ../boot/uart.h | build
	$(CC) $(LEFLAGS) -c $< -o $@
LEOBJS := build/le_start.o build/le_main.o build/le_bridge.o build/le_embed.o build/le_display.o build/le_runtime.o build/le_uart.o
build/emu68_pi5_gate.elf: $(LEOBJS) le_link.ld
	$(CC) $(LEOBJS) $(LELDFLAGS) -o $@
build/frf-pi5-emu68-gate.img: build/emu68_pi5_gate.elf
	$(OBJCOPY) -O binary $< $@
check: all
	$(READELF) -h build/emu68_be.elf
	$(READELF) -h build/emu68_pi5_gate.elf
	python3 check_gate.py
regression:
	$(MAKE) -C ../jit -j4 test
clean:
	rm -rf build
