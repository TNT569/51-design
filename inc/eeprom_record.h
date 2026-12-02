#ifndef EEPROM_RECORD_H
#define EEPROM_RECORD_H

#include "iap_eeprom.h"

/* Record layout: reserve(1) + payload + commit(1).  The commit byte is written
 * last, so a record torn by power loss is skipped instead of trusted.  There is
 * deliberately no checksum: 2 bytes of overhead keep the 8051 code small. */
#define EEPROM_RECORD_OVERHEAD 2u

bool eeprom_record_load(uint16_t address, uint8_t __xdata *payload, uint8_t length);
bool eeprom_record_save(uint16_t address, const uint8_t __xdata *payload,
                        uint8_t length);

#endif
