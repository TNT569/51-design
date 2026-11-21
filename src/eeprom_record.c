#include "eeprom_record.h"

#define RESERVED 0x00u
#define COMMITTED 0xa5u

bool eeprom_record_load(uint16_t address, uint8_t __xdata *payload, uint8_t length) {
  uint8_t index;

  if (eeprom_read(address) != RESERVED
      || eeprom_read(address + 1u + length) != COMMITTED) {
    return false;
  }
  for (index = 0; index < length; ++index) {
    payload[index] = eeprom_read(address + 1u + index);
  }
  return true;
}

bool eeprom_record_save(uint16_t address, const uint8_t __xdata *payload,
                        uint8_t length) {
  uint8_t index;

  /* A failed write occupies its slot until its sector can be erased. */
  if (!eeprom_program(address, RESERVED)) {
    return false;
  }
  for (index = 0; index < length; ++index) {
    if (!eeprom_program(address + 1u + index, payload[index])) {
      return false;
    }
  }
  return eeprom_program(address + 1u + length, COMMITTED);
}
