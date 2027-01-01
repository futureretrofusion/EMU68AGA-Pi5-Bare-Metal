# Pi5 real PiStormAGA 1.119 core linked natively for AArch64 big-endian
# regression. No Pi3/Pi4 VideoCore addresses or E-UAE CPU included.
CROSS ?= aarch64-linux-gnu-
CC := $(CROSS)gcc
QEMU ?= qemu-aarch64_be
CORE := ../../core/src
INC := ../../core/include
SOURCE := $(wildcard $(CORE)/*.c)
CFLAGS := -O2 -g0 -mbig-endian -march=armv8-a+crc -std=gnu11 -ffreestanding -fno-builtin -fno-stack-protector -fno-pie -fno-pic -ffunction-sections -fdata-sections -Wall -Wextra -DAGA_PISTORM=1 -I$(INC) -I.
LDFLAGS := -nostdlib -nostartfiles -static -no-pie -Wl,-EB -Wl,--build-id=none -Wl,--gc-sections -Wl,-Map,build/aga119_core.map
.PHONY: test clean
build:
	mkdir -p build
build/aga119_core_be: $(SOURCE) bridge.c mouse.c bridge.h mouse.h test_core_be.c test_runtime_be.c test_start_be.S | build
	$(CC) $(CFLAGS) test_start_be.S test_runtime_be.c test_core_be.c bridge.c mouse.c $(SOURCE) $(LDFLAGS) -o $@
test: build/aga119_core_be
	$(QEMU) ./build/aga119_core_be
clean:
	rm -rf build
