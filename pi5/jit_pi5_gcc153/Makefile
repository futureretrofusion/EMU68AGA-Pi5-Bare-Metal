# Emu68 68K-to-AArch64 JIT source-only cross-compile (Pi5 development).
# Exact pinned revision in .donors, no changes to original Emu68 checkout.
CROSS ?= /home/fff2025/toolchains/armtc-15.3.rel2/arm-gnu-toolchain-15.3.rel2-x86_64-aarch64_be-none-linux-gnu/bin/aarch64_be-none-linux-gnu-
CC := $(CROSS)gcc
CXX := $(CROSS)g++
AR := $(CROSS)ar
READELF := $(CROSS)readelf
DONOR ?= ../../.donors/emu68-aga119
SRC := $(DONOR)/src
CPPFLAGS := -I$(DONOR)/include
BASE := -O3 -g0 -mtune=cortex-a76 -fomit-frame-pointer -mno-outline-atomics -mbig-endian -march=armv8-a+crc -ffreestanding -fno-stack-protector -fno-pic -fno-pie -fno-unwind-tables -fno-asynchronous-unwind-tables -ffunction-sections -fdata-sections -Wall -Wextra
CFLAGS := $(BASE) -std=gnu23
CXXFLAGS := $(BASE) -std=gnu++23 -fno-exceptions -fno-rtti
FIXED_GPRS := -ffixed-x12 -ffixed-x18 -ffixed-x19 -ffixed-x20 -ffixed-x21 -ffixed-x22 -ffixed-x23 -ffixed-x24 -ffixed-x25 -ffixed-x26 -ffixed-x13 -ffixed-x14 -ffixed-x15 -ffixed-x16 -ffixed-x17 -ffixed-x27 -ffixed-x28 -ffixed-x29
FIXED_SIMD := -ffixed-q19 -ffixed-q20 -ffixed-q21 -ffixed-q22 -ffixed-q23 -ffixed-q24 -ffixed-q25 -ffixed-q26
SAVED_TEMPS := -fcall-saved-x4 -fcall-saved-x5 -fcall-saved-x6 -fcall-saved-x7 -fcall-saved-x8 -fcall-saved-x9 -fcall-saved-x10 -fcall-saved-x11
CFILES := M68k_Translator M68k_SR M68k_MULDIV M68k_MOVE M68k_EA M68k_LINE0 M68k_LINE4 M68k_LINE5 M68k_LINE6 M68k_LINE8 M68k_LINE9 M68k_LINEB M68k_LINEC M68k_LINED M68k_LINEE M68k_LINEF M68k_Exception M68k_ExceptionEntry M68k_CC ExecutionLoop cache
CXXFILES := TranslatorContext LRUCache ReturnStack
OBJS := $(addprefix build/,$(addsuffix .o,$(CFILES) $(CXXFILES))) build/RegisterAllocator64.o
TARGET := build/libemu68_jit_be.a
.PHONY: all verify test clean
all: $(TARGET)
$(TARGET): $(OBJS)
	$(AR) rcs $@ $^
build:
	mkdir -p build
build/%.o: $(SRC)/%.c | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(FIXED_SIMD) -c $< -o $@
build/%.o: $(SRC)/%.cpp | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(FIXED_SIMD) -c $< -o $@
build/ExecutionLoop.o: $(SRC)/ExecutionLoop.c | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(FIXED_SIMD) $(FIXED_GPRS) -c $< -o $@
build/M68k_ExceptionEntry.o: $(SRC)/M68k_ExceptionEntry.c | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(FIXED_SIMD) $(FIXED_GPRS) $(SAVED_TEMPS) -c $< -o $@
build/RegisterAllocator64.o: $(SRC)/aarch64/RegisterAllocator64.c | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(FIXED_SIMD) -c $< -o $@
verify: $(TARGET)
	$(READELF) -h build/M68k_Translator.o
	$(READELF) -h build/ExecutionLoop.o
test: verify
	$(MAKE) -C tests -f Makefile.host test
	$(MAKE) -C tests test
	$(MAKE) -C tests -f Makefile.moveq test
	$(MAKE) -C tests -f Makefile.unit test
	python3 check_abi.py
clean:
	rm -rf build
