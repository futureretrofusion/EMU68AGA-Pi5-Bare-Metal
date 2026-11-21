CROSS ?= aarch64-linux-gnu-
CC := $(CROSS)gcc
OBJCOPY := $(CROSS)objcopy
READELF := $(CROSS)readelf
CFLAGS := -O2 -g -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -mgeneral-regs-only -march=armv8-a -std=c11 -Wall -Wextra -Werror -I.
ASFLAGS := -g -ffreestanding -march=armv8-a
LDFLAGS := -nostdlib -nostartfiles -no-pie -Wl,--build-id=none -Wl,-T,linker.ld -Wl,-Map,build/frf-pi5-diag.map
OBJS := build/start.o build/main.o build/uart.o
.PHONY: all check clean
all: build/frf-pi5-diag.img
build:
	mkdir -p build
build/start.o: start.S | build
	$(CC) $(ASFLAGS) -c $< -o $@
build/main.o: main.c uart.h | build
	$(CC) $(CFLAGS) -c $< -o $@
build/uart.o: uart.c uart.h | build
	$(CC) $(CFLAGS) -c $< -o $@
build/frf-pi5-diag.elf: $(OBJS) linker.ld
	$(CC) $(OBJS) $(LDFLAGS) -o $@
build/frf-pi5-diag.img: build/frf-pi5-diag.elf
	$(OBJCOPY) -O binary $< $@
check: all
	$(READELF) -h build/frf-pi5-diag.elf
	$(READELF) -l build/frf-pi5-diag.elf
clean:
	rm -rf build
