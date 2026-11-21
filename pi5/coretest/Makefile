CC ?= cc
CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -Wall -Wextra -Werror
INCLUDES := -I../../core/include -I../../core/src
SRCS := $(wildcard ../../core/src/*.c)
TARGET := build/aga_core_smoke

CROSS ?= aarch64-linux-gnu-
CROSS_CC := $(CROSS)gcc
CROSS_AR := $(CROSS)ar
ARMFLAGS := -O2 -g -std=c11 -Wall -Wextra -Werror -ffreestanding -fno-stack-protector -DAGA_PISTORM
ARM_OBJS := $(patsubst ../../core/src/%.c,build/arm64/%.o,$(SRCS))
ARM_LIB := build/arm64/libaga119.a

.PHONY: all test arm64 clean
all: $(TARGET)
$(TARGET): main.c $(SRCS)
	@mkdir -p build
	$(CC) $(CFLAGS) $(INCLUDES) main.c $(SRCS) -o $@
test: $(TARGET)
	./$(TARGET)
build/arm64/%.o: ../../core/src/%.c
	@mkdir -p build/arm64
	$(CROSS_CC) $(ARMFLAGS) $(INCLUDES) -c $< -o $@
$(ARM_LIB): $(ARM_OBJS)
	$(CROSS_AR) rcs $@ $^
arm64: $(ARM_LIB)
clean:
	rm -rf build
