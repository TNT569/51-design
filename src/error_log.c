#include "error_log.h"

#include <string.h>

#include "settings.h"

#define BITMAP_BYTES (ERROR_LOG_CAPACITY / 8u)
#define PAYLOAD_BYTES (BITMAP_BYTES + 2u + 4u)

static __idata uint8_t errors[BITMAP_BYTES];
static __idata Settings current_settings;

#ifndef WORD_TESTER_SIMULATOR

#include "eeprom_record.h"
#include "iap_eeprom.h"

#define RECORD_SIZE 16u
#define SLOTS_PER_SECTOR (EEPROM_SECTOR_SIZE / RECORD_SIZE)

static __xdata uint8_t payload[PAYLOAD_BYTES];
static __idata uint8_t used[2];
static __idata uint8_t active_sector;
static __idata uint16_t generation;

static uint16_t sector_address(uint8_t sector) {
  return EEPROM_BASE + (uint16_t)sector * EEPROM_SECTOR_SIZE;
}

static uint16_t slot_address(uint8_t sector, uint8_t slot) {
  return sector_address(sector) + (uint16_t)slot * RECORD_SIZE;
}

static bool append_record(void) {
  uint8_t sector = active_sector;
  uint8_t slot = used[sector];
  uint16_t next = generation + 1u;

  if (slot == SLOTS_PER_SECTOR) {
    sector ^= 1u;
    /* Keep the newest committed snapshot while recycling the other sector. */
    if (!eeprom_erase(sector_address(sector))) {
      return false;
    }
    slot = 0;
  }
  payload[0] = (uint8_t)next;
  payload[1] = (uint8_t)(next >> 8);
  memcpy(payload + 2, errors, BITMAP_BYTES);
  payload[2 + BITMAP_BYTES] = current_settings.menu_mode;
  payload[3 + BITMAP_BYTES] = current_settings.word_index;
  payload[4 + BITMAP_BYTES] = current_settings.correct;
  payload[5 + BITMAP_BYTES] = current_settings.page;
  if (!eeprom_record_save(slot_address(sector, slot), payload, PAYLOAD_BYTES)) {
    return false;
  }
  used[sector] = (uint8_t)(slot + 1u);
  active_sector = sector;
  generation = next;
  return true;
}

#endif

void error_log_init(void) {
  memset(errors, 0, sizeof(errors));
  memset(&current_settings, 0, sizeof(current_settings));
#ifndef WORD_TESTER_SIMULATOR
  {
    uint8_t sector;
    uint8_t slot;
    bool found = false;

    memset(used, 0, sizeof(used));
    active_sector = 0;
    generation = 0;
    for (sector = 0; sector < 2u; ++sector) {
      for (slot = 0; slot < SLOTS_PER_SECTOR; ++slot) {
        uint16_t address = slot_address(sector, slot);
        uint16_t sequence;
        uint16_t delta;

        if (eeprom_read(address) == EEPROM_ERASED) {
          continue;
        }
        used[sector] = (uint8_t)(slot + 1u);
        if (!eeprom_record_load(address, payload, PAYLOAD_BYTES)) {
          continue;
        }
        sequence = (uint16_t)(payload[0] | ((uint16_t)payload[1] << 8));
        delta = (uint16_t)(sequence - generation);
        if (!found || (delta != 0u && delta < 0x8000u)) {
          generation = sequence;
          active_sector = sector;
          memcpy(errors, payload + 2, BITMAP_BYTES);
          current_settings.menu_mode = payload[2 + BITMAP_BYTES];
          current_settings.word_index = payload[3 + BITMAP_BYTES];
          current_settings.correct = payload[4 + BITMAP_BYTES];
          current_settings.page = payload[5 + BITMAP_BYTES];
          found = true;
        }
      }
    }
  }
#endif
}

bool error_log_get(uint8_t id) {
  return id < ERROR_LOG_CAPACITY && (errors[id >> 3] & (1u << (id & 7u)));
}

bool error_log_set(uint8_t id, bool missed) {
  uint8_t byte = (uint8_t)(id >> 3);
  uint8_t mask = (uint8_t)(1u << (id & 7u));

  if (id >= ERROR_LOG_CAPACITY) {
    return false;
  }
  if (error_log_get(id) == missed) {
    return true;
  }
  errors[byte] ^= mask;
#ifndef WORD_TESTER_SIMULATOR
  if (!append_record()) {
    errors[byte] ^= mask;
    return false;
  }
#endif
  return true;
}

bool error_log_clear_all(void) {
  uint8_t index;
  uint8_t empty = 1;

  for (index = 0; index < BITMAP_BYTES; ++index) {
    if (errors[index]) {
      empty = 0;
      break;
    }
  }
  if (empty) {
    return true;
  }
#ifndef WORD_TESTER_SIMULATOR
  memset(errors, 0, sizeof(errors));
  if (!append_record()) {
    return false;
  }
  return true;
#else
  (void)index;
  memset(errors, 0, sizeof(errors));
  return true;
#endif
}

void settings_load(Settings *settings) {
  *settings = current_settings;
}

bool settings_save(const Settings *settings) {
  Settings previous;

  if (memcmp(&current_settings, settings, sizeof(*settings)) == 0) {
    return true;
  }
  previous = current_settings;
  current_settings = *settings;
#ifndef WORD_TESTER_SIMULATOR
  if (!append_record()) {
    current_settings = previous;
    return false;
  }
#endif
  return true;
}
