#ifndef IAP_EEPROM_H
#define IAP_EEPROM_H

#include <stdbool.h>
#include <stdint.h>

/* The data flash starts right after the program flash, so the base depends on
 * the part: STC89C52RC (8K) -> 0x2000, STC89C54RD+ (16K) -> 0x4000,
 * STC89C58RD+ (32K) -> 0x8000. Override with -DEEPROM_BASE=... on the command
 * line when the code size changes. */
#ifndef EEPROM_BASE
#define EEPROM_BASE 0x2000u
#endif
#define EEPROM_SIZE 0x1000u
#define EEPROM_END (EEPROM_BASE + EEPROM_SIZE)
#define EEPROM_SECTOR_SIZE 512u
#define EEPROM_ERASED 0xffu

uint8_t eeprom_read(uint16_t address);
bool eeprom_program(uint16_t address, uint8_t value);
bool eeprom_erase(uint16_t address);

#endif
