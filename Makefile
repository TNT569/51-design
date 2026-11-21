SDCC ?= sdcc
PYTHON ?= python3
BUILD_DIR := build
TARGET := $(BUILD_DIR)/main
SOURCES := $(wildcard src/*.c)
XRAM_SIZE := 256
OPT ?= --opt-code-size
ifeq ($(SIMULATOR),1)
# The simulator keeps the 8052 internal XRAM: the display row cache and the
# word buffers live there on the real part too. Only flash-backed features
# (IAP EEPROM, UART import) are compiled out.
CPPFLAGS += -DWORD_TESTER_SIMULATOR
SOURCES := $(filter-out src/eeprom_record.c src/iap_eeprom.c src/serial_vocab.c src/uart.c,$(SOURCES))
endif
CODE_SIZE ?= 8192
EEPROM_BASE ?= 0x2000
DEVICE_FLAGS := -mmcs51 --model-small --iram-size 256 --xram-loc 0 --xram-size $(XRAM_SIZE) --code-size $(CODE_SIZE)
CPPFLAGS += -DEEPROM_BASE=$(EEPROM_BASE)
HEADERS := $(wildcard inc/*.h)
OBJECTS := $(patsubst src/%.c,$(BUILD_DIR)/%.rel,$(SOURCES))
TOOLS := tools/vocab_gen.py tools/ui_gen.py tools/check_encoding.py

.PHONY: all sim clean vocab ui check-encoding check-generated hosttest lcdtest

all: $(TARGET).hex
	@echo "device image : $(TARGET).hex"
	@echo "simulation   : $(BUILD_DIR)/sim/main.hex  (drives no real LCD)"

lcdtest: $(BUILD_DIR)/lcdtest.hex
	@echo "panel smoke test: $(BUILD_DIR)/lcdtest.hex"

LCDTEST_OBJECTS := $(BUILD_DIR)/lcdtest_main.rel $(BUILD_DIR)/lcdtest_lcd.rel

$(BUILD_DIR)/lcdtest_lcd.rel: src/lcd12864.c $(HEADERS) Makefile | $(BUILD_DIR)
	$(SDCC) $(DEVICE_FLAGS) $(CPPFLAGS) --std-c99 $(OPT) -Iinc -c -o $@ $<

$(BUILD_DIR)/lcdtest_main.rel: tools/lcdtest_main.c $(HEADERS) Makefile | $(BUILD_DIR)
	$(SDCC) $(DEVICE_FLAGS) $(CPPFLAGS) --std-c99 $(OPT) -Iinc -c -o $@ $<

$(BUILD_DIR)/lcdtest.hex: $(LCDTEST_OBJECTS) Makefile
	$(SDCC) $(DEVICE_FLAGS) --out-fmt-ihx -o $@ $(LCDTEST_OBJECTS)

sim:
	$(MAKE) BUILD_DIR=$(BUILD_DIR)/sim SIMULATOR=1 all

vocab: inc/vocab_builtin.h
ui: inc/ui_text.h
check-encoding:
	$(PYTHON) tools/check_encoding.py

check-generated:
	$(PYTHON) tools/vocab_gen.py --check
	$(PYTHON) tools/ui_gen.py --check

inc/vocab_builtin.h: data/vocab.csv tools/vocab_gen.py
	$(PYTHON) tools/vocab_gen.py -i $< -o $@

inc/ui_text.h: data/ui_text.utf8.h tools/ui_gen.py
	$(PYTHON) tools/ui_gen.py -i $< -o $@

HOST_SOURCES := tools/host_protocol_test.c tools/host_stubs.c \
	src/serial_vocab.c src/vocab.c src/eeprom_record.c src/error_log.c
HOST_HEADERS := $(wildcard inc/*.h) tools/sdcc_compat.h

hosttest: $(HOST_SOURCES) $(HOST_HEADERS) Makefile | $(BUILD_DIR)
	$(CC) -std=c99 -Wall -Wextra -DWORD_TESTER_HOST -DEEPROM_BASE=$(EEPROM_BASE) \
	  -include tools/sdcc_compat.h -Iinc -o $(BUILD_DIR)/hosttest $(HOST_SOURCES)
	./$(BUILD_DIR)/hosttest

$(TARGET).hex: $(OBJECTS)
	$(SDCC) $(DEVICE_FLAGS) --out-fmt-ihx -o $@ $^

$(BUILD_DIR)/%.rel: src/%.c $(HEADERS) $(TOOLS) Makefile | $(BUILD_DIR)
	$(SDCC) $(DEVICE_FLAGS) $(CPPFLAGS) --std-c99 $(OPT) -Iinc -c -o $@ $<

ifeq ($(OS),Windows_NT)
WINDOWS_BUILD_DIR := $(subst /,\,$(BUILD_DIR))

$(BUILD_DIR):
	@if not exist "$(WINDOWS_BUILD_DIR)" mkdir "$(WINDOWS_BUILD_DIR)"

clean:
	@if exist "$(WINDOWS_BUILD_DIR)" rmdir /s /q "$(WINDOWS_BUILD_DIR)"
else
$(BUILD_DIR):
	mkdir -p -- "$(BUILD_DIR)"

clean:
	rm -rf -- "$(BUILD_DIR)"
endif
