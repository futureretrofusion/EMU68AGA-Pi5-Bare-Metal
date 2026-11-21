# BE8 AArch64 JIT code publication test under QEMU user-mode.
CROSS ?= aarch64-linux-gnu-
CC := $(CROSS)gcc
READELF := $(CROSS)readelf
QEMU ?= qemu-aarch64_be
DONOR ?= ../../../.donors/emu68-aga119
FLAGS := -O2 -g -mbig-endian -march=armv8-a -std=gnu11 -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -fno-unwind-tables -Wall -Wextra
LD := -nostdlib -nostartfiles -static -no-pie -Wl,-EB -Wl,-e,_start -Wl,--build-id=none
TARGET := build/jit_a64_cache_qemu_be
.PHONY: test verify clean
$(TARGET): start.S main.c ../jit_sync.c ../jit_sync.h ../jit_address.c ../jit_address.h
	@mkdir -p build
	$(CC) $(FLAGS) -I. -I.. -I$(DONOR)/include start.S main.c ../jit_sync.c ../jit_address.c $(LD) -o $@
verify: $(TARGET)
	$(READELF) -h $(TARGET)
test: $(TARGET)
	$(QEMU) ./$(TARGET)
clean:
	rm -rf build
