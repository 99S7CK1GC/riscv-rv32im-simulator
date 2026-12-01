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
	python3 -m py_compile tools/assembler.py interactive_sim.py
	python3 tools/assembler.py tests/fibonacci.s $(BUILD_DIR)/fib_check.bin $(BUILD_DIR)/fib_check.hex
	cmp $(BUILD_DIR)/fib_check.bin tests/fibonacci.bin
	python3 tools/assembler.py tests/test_rv32im.s $(BUILD_DIR)/test_rv32im.bin $(BUILD_DIR)/test_rv32im.hex
	./$(SIM_BIN) $(BUILD_DIR)/test_rv32im.bin
	python3 tools/assembler.py tests/test_recursion.s $(BUILD_DIR)/test_recursion.bin $(BUILD_DIR)/test_recursion.hex
	./$(SIM_BIN) $(BUILD_DIR)/test_recursion.bin
	python3 tools/assembler.py tests/test_strings.s $(BUILD_DIR)/test_strings.bin $(BUILD_DIR)/test_strings.hex
	./$(SIM_BIN) $(BUILD_DIR)/test_strings.bin
	./$(SIM_BIN) --stats tests/fibonacci.bin
	node tests/test_visual_cpu.mjs

clean:
	rm -rf $(BUILD_DIR)
