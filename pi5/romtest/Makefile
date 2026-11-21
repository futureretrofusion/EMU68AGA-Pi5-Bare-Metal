# Pi5-only ROM mapping abstraction. No copyrighted ROM data bundled.
CC ?= cc
CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -Wall -Wextra -Werror -pedantic
ARM_CC ?= aarch64-linux-gnu-gcc
.PHONY: test arm64 clean
build:
	mkdir -p build
build/rommap.o: rommap.c rommap.h | build
	$(CC) $(CFLAGS) -c rommap.c -o $@
build/rommap_test: rommap_test.c build/rommap.o rommap.h
	$(CC) $(CFLAGS) rommap_test.c build/rommap.o -o $@
test: build/rommap_test
	./build/rommap_test
arm64: | build
	$(ARM_CC) -O2 -g -ffreestanding -fno-builtin -march=armv8-a -std=c11 -Wall -Wextra -Werror -c rommap.c -o build/rommap-aarch64.o
clean:
	rm -rf build
