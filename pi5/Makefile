CC ?= cc
CFLAGS ?= -O2 -g
CPPFLAGS += -Iinclude
CFLAGS += -std=c11 -Wall -Wextra -Werror -pedantic
TARGET = build/pi5_hal_smoke
.PHONY: all test clean
all: $(TARGET)
$(TARGET): tests/hal_smoke.c src/pi5_hal.c include/pi5_hal.h
	@mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/hal_smoke.c src/pi5_hal.c -o $(TARGET)
test: $(TARGET)
	./$(TARGET)
clean:
	rm -rf build
