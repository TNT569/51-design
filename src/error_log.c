#include "error_log.h"

#include <string.h>

#define BITMAP_BYTES (ERROR_LOG_CAPACITY / 8u)
/* seq(2) + bitmap(6) + bank(1) + count(1) */
#define PAYLOAD_BYTES (2u + BITMAP_BYTES + 2u)

static __idata uint8_t errors[BITMAP_BYTES];
static __idata uint8_t active_bank;
static __idata uint8_t active_count;

#ifndef WORD_TESTER_SIMULATOR

#include "eeprom_record.h"
#include "iap_eeprom.h"

#define RECORD_SIZE (PAYLOAD_BYTES + EEPROM_RECORD_OVERHEAD)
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

static void fill_payload(void) {
  uint8_t index;

  payload[0] = (uint8_t)generation;
  payload[1] = (uint8_t)(generation >> 8);
  for (index = 0; index < BITMAP_BYTES; ++index) {
    payload[2 + index] = errors[index];
  }
  payload[2 + BITMAP_BYTES] = active_bank;
  payload[3 + BITMAP_BYTES] = active_count;
}

static bool append_record(void) {
  uint8_t sector = active_sector;
  uint8_t slot = used[sector];

  if (slot == SLOTS_PER_SECTOR) {
    sector ^= 1u;
    /* Keep the newest committed snapshot while recycling the other sector. */
    if (!eeprom_erase(sector_address(sector))) {
      return false;
    }
    slot = 0;
  }
  ++generation;
  fill_payload();
  if (!eeprom_record_save(slot_address(sector, slot), payload, PAYLOAD_BYTES)) {
    return false;
  }
  used[sector] = (uint8_t)(slot + 1u);
  active_sector = sector;
  return true;
}

#endif

void error_log_init(void) {
  memset(errors, 0, sizeof(errors));
  active_bank = 0;
  active_count = 0;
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
          {
            uint8_t index;
            for (index = 0; index < BITMAP_BYTES; ++index) {
              errors[index] = payload[2 + index];
            }
          }
          active_bank = payload[2 + BITMAP_BYTES];
          active_count = payload[3 + BITMAP_BYTES];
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

void library_state(uint8_t *bank, uint8_t *count) {
  *bank = active_bank;
  *count = active_count;
}

#ifndef WORD_TESTER_SIMULATOR
/* Apply a bitmap change and persist it; roll everything back if the append
 * fails, so RAM never claims something the EEPROM does not hold. */
static bool commit_fields(uint8_t bitmap_byte, uint8_t bitmap_mask, bool clear) {
  __idata uint8_t saved[BITMAP_BYTES];
  uint8_t saved_bank = active_bank;
  uint8_t saved_count = active_count;
  uint8_t index;

  for (index = 0; index < BITMAP_BYTES; ++index) {
    saved[index] = errors[index];
  }
  if (clear) {
    memset(errors, 0, sizeof(errors));
  } else {
    errors[bitmap_byte] ^= bitmap_mask;
  }
  if (!append_record()) {
    for (index = 0; index < BITMAP_BYTES; ++index) {
      errors[index] = saved[index];
    }
    active_bank = saved_bank;
    active_count = saved_count;
    return false;
  }
  return true;
}
#endif

bool error_log_set(uint8_t id, bool missed) {
  uint8_t byte = (uint8_t)(id >> 3);
  uint8_t mask = (uint8_t)(1u << (id & 7u));

  if (id >= ERROR_LOG_CAPACITY) {
    return false;
  }
  if (error_log_get(id) == missed) {
    return true;
  }
#ifndef WORD_TESTER_SIMULATOR
  return commit_fields(byte, mask, false);
#else
  errors[byte] ^= mask;
  return true;
#endif
}

bool error_log_clear_all(void) {
  uint8_t index;

  for (index = 0; index < BITMAP_BYTES; ++index) {
    if (errors[index]) {
      break;
    }
  }
  if (index == BITMAP_BYTES) {
    return true;
  }
#ifndef WORD_TESTER_SIMULATOR
  return commit_fields(0, 0, true);
#else
  memset(errors, 0, sizeof(errors));
  return true;
#endif
}

bool library_commit(uint8_t bank, uint8_t count) {
  uint8_t previous_bank = active_bank;
  uint8_t previous_count = active_count;

  active_bank = bank;
  active_count = count;
#ifndef WORD_TESTER_SIMULATOR
  if (!commit_fields(0, 0, true)) {
    active_bank = previous_bank;
    active_count = previous_count;
    return false;
  }
#else
  memset(errors, 0, sizeof(errors));
#endif
  return true;
}
