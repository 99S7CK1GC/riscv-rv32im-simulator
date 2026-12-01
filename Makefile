CC := gcc
CFLAGS := -std=c11 -O2 -Wall -Wextra -Werror -Iinclude

BUILD_DIR := build
CORE_SRCS := src/bus.c src/instruction.c src/cpu.c src/elf_loader.c
CORE_OBJS := $(patsubst src/%.c,$(BUILD_DIR)/%.o,$(CORE_SRCS))

SIM_BIN := $(BUILD_DIR)/riscv-sim
TEST_BIN := $(BUILD_DIR)/test_cpu

.PHONY: all clean test

all: $(SIM_BIN)

$(BUILD_DIR):
	@mkdir -p $(BUILD_DIR)

$(BUILD_DIR)/%.o: src/%.c include/*.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(SIM_BIN): $(CORE_OBJS) $(BUILD_DIR)/main.o
	$(CC) $(CFLAGS) $^ -o $@

$(TEST_BIN): $(CORE_OBJS) tests/test_cpu.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $^ -o $@

test: $(SIM_BIN) $(TEST_BIN)
	./$(TEST_BIN)
	./$(SIM_BIN) --stats tests/fibonacci.bin

clean:
	rm -rf $(BUILD_DIR)
