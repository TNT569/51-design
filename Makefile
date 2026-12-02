SDCC ?= sdcc
PYTHON ?= python3
BUILD_DIR := build
TARGET := $(BUILD_DIR)/main
SOURCES := $(wildcard src/*.c)
OPT ?= --opt-code-size
CODE_SIZE ?= 8192
EEPROM_BASE ?= 0x2000

# Profiles
#   make      STC89C52RC: real LCD, IAP EEPROM, UART import, XRAM buffers
#   make sim  AT89C52: real SPI, no on-chip EEPROM/UART, no MOVX (XRAM 0),
#             same delays as the device - runs in Proteus / s51
ifeq ($(SIM),1)
XRAM_SIZE := 0
CPPFLAGS += -DWORD_TESTER_SIMULATOR -DWORD_TESTER_NO_XRAM
SOURCES := $(filter-out src/eeprom_record.c src/iap_eeprom.c \
	src/serial_vocab.c src/uart.c,$(SOURCES))
else
XRAM_SIZE := 256
endif

DEVICE_FLAGS := -mmcs51 --model-small --iram-size 256 --xram-loc 0 \
	--xram-size $(XRAM_SIZE) --code-size $(CODE_SIZE)
CPPFLAGS += -DEEPROM_BASE=$(EEPROM_BASE)

HEADERS := $(wildcard inc/*.h)
OBJECTS := $(patsubst src/%.c,$(BUILD_DIR)/%.rel,$(SOURCES))
GENERATORS := tools/vocab_gen.py tools/ui_gen.py tools/check_encoding.py

.PHONY: all sim clean vocab ui check-encoding check-generated

all: $(TARGET).hex
	@echo "device image: $(TARGET).hex"
	@echo "AT89C52 sim: $(BUILD_DIR)/sim/main.hex  (make sim)"

sim:
	$(MAKE) BUILD_DIR=$(BUILD_DIR)/sim SIM=1 all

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

$(TARGET).hex: $(OBJECTS)
	$(SDCC) $(DEVICE_FLAGS) --out-fmt-ihx -o $@ $^

$(BUILD_DIR)/%.rel: src/%.c $(HEADERS) $(GENERATORS) Makefile | $(BUILD_DIR)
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
