SDCC ?= sdcc
PYTHON ?= python3
BUILD_DIR := build
TARGET := $(BUILD_DIR)/main
SOURCES := $(wildcard src/*.c)
XRAM_SIZE := 256
OPT ?= --opt-code-size
# Profiles:
#   make          STC89C52RC: real LCD, IAP EEPROM, UART import, XRAM buffers
#   make sim      UI only: LCD stub (idata frame buffer), no EEPROM/UART     -> s51 row dump
#   make simlcd   real LCD, no EEPROM/UART, NO XRAM (AT89C52 / simulator)    -> Proteus + ST7920
ifeq ($(SIMULATOR),1)
CPPFLAGS += -DWORD_TESTER_SIMULATOR -DWORD_TESTER_LCD_STUB -DWORD_TESTER_FAST_TIMING
SOURCES := $(filter-out src/eeprom_record.c src/iap_eeprom.c src/serial_vocab.c src/uart.c,$(SOURCES))
endif
ifeq ($(SIMLCD),1)
XRAM_SIZE := 0
CPPFLAGS += -DWORD_TESTER_SIMULATOR -DWORD_TESTER_NO_XRAM
SOURCES := $(filter-out src/eeprom_record.c src/iap_eeprom.c src/serial_vocab.c src/uart.c,$(SOURCES))
endif
CODE_SIZE ?= 8192
BRINGUP_FLAGS := -mmcs51 --model-small --iram-size 256 --xram-loc 0 --xram-size 0 --code-size $(CODE_SIZE)
EEPROM_BASE ?= 0x2000
DEVICE_FLAGS := -mmcs51 --model-small --iram-size 256 --xram-loc 0 --xram-size $(XRAM_SIZE) --code-size $(CODE_SIZE)
CPPFLAGS += -DEEPROM_BASE=$(EEPROM_BASE)
HEADERS := $(wildcard inc/*.h)
OBJECTS := $(patsubst src/%.c,$(BUILD_DIR)/%.rel,$(SOURCES))
TOOLS := tools/vocab_gen.py tools/ui_gen.py tools/check_encoding.py

.PHONY: all sim simlcd clean vocab ui check-encoding check-generated hosttest framecheck lcdtest uarttest pantest

all: $(TARGET).hex
	@echo "device image : $(TARGET).hex"
	@echo "simulation   : $(BUILD_DIR)/sim/main.hex  (LCD stub, s51 row dump)"
	@echo "sim + display: $(BUILD_DIR)/simlcd/main.hex (AT89C52, real SPI, no XRAM)"

lcdtest: $(BUILD_DIR)/lcdtest.hex
	@echo "panel smoke test: $(BUILD_DIR)/lcdtest.hex"

uarttest: $(BUILD_DIR)/uarttest.hex
	@echo "UART + LCD sweep probe: $(BUILD_DIR)/uarttest.hex"

pantest: $(BUILD_DIR)/pantest.hex
	@echo "panel blink test: $(BUILD_DIR)/pantest.hex"

$(BUILD_DIR)/pantest_main.rel: tools/pantest_main.c $(HEADERS) Makefile | $(BUILD_DIR)
	$(SDCC) $(BRINGUP_FLAGS) --std-c99 $(OPT) -Iinc -c -o $@ $<

$(BUILD_DIR)/pantest.hex: $(BUILD_DIR)/pantest_main.rel Makefile
	$(SDCC) $(BRINGUP_FLAGS) --out-fmt-ihx -o $@ $(BUILD_DIR)/pantest_main.rel

$(BUILD_DIR)/uarttest_main.rel: tools/uarttest_main.c $(HEADERS) Makefile | $(BUILD_DIR)
	$(SDCC) $(BRINGUP_FLAGS) --std-c99 $(OPT) -Iinc -c -o $@ $<

$(BUILD_DIR)/uarttest.hex: $(BUILD_DIR)/uarttest_main.rel Makefile
	$(SDCC) $(BRINGUP_FLAGS) --out-fmt-ihx -o $@ $(BUILD_DIR)/uarttest_main.rel

LCDTEST_OBJECTS := $(BUILD_DIR)/lcdtest_main.rel $(BUILD_DIR)/lcdtest_lcd.rel

# The bring-up image must run on an AT89C52 as well, so it keeps every buffer in
# idata (-DWORD_TESTER_NO_XRAM) and uses no MOVX at all.
$(BUILD_DIR)/lcdtest_lcd.rel: src/lcd12864.c $(HEADERS) Makefile | $(BUILD_DIR)
	$(SDCC) $(DEVICE_FLAGS) $(CPPFLAGS) -DWORD_TESTER_NO_XRAM --std-c99 $(OPT) -Iinc -c -o $@ $<

$(BUILD_DIR)/lcdtest_main.rel: tools/lcdtest_main.c $(HEADERS) Makefile | $(BUILD_DIR)
	$(SDCC) $(DEVICE_FLAGS) $(CPPFLAGS) -DWORD_TESTER_NO_XRAM --std-c99 $(OPT) -Iinc -c -o $@ $<

$(BUILD_DIR)/lcdtest.hex: $(LCDTEST_OBJECTS) Makefile
	$(SDCC) $(DEVICE_FLAGS) --out-fmt-ihx -o $@ $(LCDTEST_OBJECTS)

sim:
	$(MAKE) BUILD_DIR=$(BUILD_DIR)/sim SIMULATOR=1 all

simlcd:
	$(MAKE) BUILD_DIR=$(BUILD_DIR)/simlcd SIMLCD=1 all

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

FRAMES ?= /tmp/frames.bin

framecheck: $(BUILD_DIR)/hostframes
	$(PYTHON) tools/vocab_import.py --dry-run $(FRAMES)
	./$(BUILD_DIR)/hostframes $(FRAMES)

$(BUILD_DIR)/hostframes: tools/host_frames.c tools/host_stubs.c \
	src/serial_vocab.c src/vocab.c src/eeprom_record.c src/error_log.c $(HOST_HEADERS) | $(BUILD_DIR)
	$(CC) -std=c99 -Wall -Wextra -DWORD_TESTER_HOST -DEEPROM_BASE=$(EEPROM_BASE) \
	  -include tools/sdcc_compat.h -Iinc -o $@ \
	  tools/host_frames.c tools/host_stubs.c src/serial_vocab.c src/vocab.c \
	  src/eeprom_record.c src/error_log.c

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
