# Standalone Pi5-specific hardware diagnostic. Does not use Pi3/Pi4 build paths.
CROSS ?= aarch64-linux-gnu-
CC := $(CROSS)gcc
OBJCOPY := $(CROSS)objcopy
READELF := $(CROSS)readelf
CFLAGS := -O2 -g -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -mgeneral-regs-only -march=armv8-a -std=c11 -Wall -Wextra -Werror -I. -I../boot -I../jit
ASFLAGS := -g -ffreestanding -march=armv8-a
LDFLAGS := -nostdlib -nostartfiles -no-pie -Wl,--build-id=none -Wl,-T,linker.ld -Wl,-Map,build/frf-pi5-stage.map
OBJS := build/start.o build/main.o build/mmu.o build/display.o build/runtime.o build/uart.o build/jit_address.o build/jit_sync.o
.PHONY: all check clean
all: build/frf-pi5-stage.img
build:
	mkdir -p build
build/start.o: start.S | build
	$(CC) $(ASFLAGS) -c $< -o $@
build/main.o: main.c mmu.h ../boot/uart.h ../jit/jit_address.h | build
	$(CC) $(CFLAGS) -c $< -o $@
build/mmu.o: mmu.c mmu.h | build
	$(CC) $(CFLAGS) -c $< -o $@
build/display.o: display.c display.h | build
	$(CC) $(CFLAGS) -c $< -o $@
build/runtime.o: runtime.c | build
	$(CC) $(CFLAGS) -c $< -o $@
build/uart.o: ../boot/uart.c ../boot/uart.h | build
	$(CC) $(CFLAGS) -c $< -o $@
build/jit_address.o: ../jit/jit_address.c ../jit/jit_address.h | build
	$(CC) $(CFLAGS) -c $< -o $@
build/jit_sync.o: ../jit/jit_sync.c ../jit/jit_sync.h | build
	$(CC) $(CFLAGS) -c $< -o $@
build/frf-pi5-stage.elf: $(OBJS) linker.ld
	$(CC) $(OBJS) $(LDFLAGS) -o $@
build/frf-pi5-stage.img: build/frf-pi5-stage.elf
	$(OBJCOPY) -O binary $< $@
check: all
	$(READELF) -h build/frf-pi5-stage.elf
	$(READELF) -l build/frf-pi5-stage.elf
	python3 check_image.py
clean:
	rm -rf build
