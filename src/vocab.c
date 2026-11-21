#include "vocab.h"

#include <string.h>

#include "error_log.h"
#include "vocab_builtin.h"

#include "eeprom_record.h"
#include "iap_eeprom.h"

#define BUILTIN_COUNT BUILTIN_WORD_COUNT
#define VOCAB_CAPACITY (BUILTIN_COUNT + VOCAB_DATA_SLOTS)
#define BITMAP_BYTES ((VOCAB_CAPACITY + 7u) / 8u)
#define VOCAB_BANK_SECTORS (VOCAB_SLOTS_PER_BANK / VOCAB_SLOTS_PER_SECTOR)
#define VOCAB_BANK_BYTES (VOCAB_BANK_SECTORS * VOCAB_SECTOR_BYTES)
#define VOCAB_BANK_BASE (EEPROM_BASE + 0x400u)

typedef char ErrorsFitBitmap[(VOCAB_CAPACITY <= ERROR_LOG_CAPACITY) ? 1 : -1];
typedef char WordFitsSlot[(sizeof(Word) + EEPROM_RECORD_OVERHEAD <= VOCAB_SLOT_SIZE) ? 1 : -1];
typedef char SlotsPerSectorFit[(VOCAB_SLOTS_PER_SECTOR * VOCAB_SLOT_SIZE
                                <= VOCAB_SECTOR_BYTES) ? 1 : -1];

typedef struct {
  uint8_t magic0;
  uint8_t magic1;
  uint8_t generation;
  uint8_t count;
  uint8_t valid[4];
} BankHeader;

__xdata Word vocab_word;
static __xdata uint8_t misses[BITMAP_BYTES];
static __xdata uint8_t selection[BITMAP_BYTES];
static __xdata uint8_t error_selection[BITMAP_BYTES];
static __xdata uint8_t valid_slots[4];
static __idata uint8_t active_bank;
static __idata uint8_t bank_generation;
static __idata uint8_t dynamic_count;
static __xdata uint8_t graded[BITMAP_BYTES];
static __idata uint8_t total;
static __idata uint8_t graded_count;
static __idata uint8_t known_count;
static __idata uint8_t error_total;

#ifndef WORD_TESTER_SIMULATOR
static __idata uint8_t staging_bank;
static __idata uint8_t staging_count;
static __idata uint8_t staging_written;
static __xdata uint8_t staged[4];
static __idata bool importing;
#endif

static uint8_t word_mask(uint8_t index) {
  return (uint8_t)(1u << (index & 7u));
}

#ifndef WORD_TESTER_SIMULATOR
/* Records never straddle a sector, so the slot address is computed per sector
 * (11 slots x 46 bytes = 506 of 512 bytes used). */
static uint16_t slot_address(uint8_t bank, uint8_t slot) {
  return (uint16_t)(VOCAB_BANK_BASE + (uint16_t)bank * VOCAB_BANK_BYTES
                    + (uint16_t)(slot / VOCAB_SLOTS_PER_SECTOR) * VOCAB_SECTOR_BYTES
                    + (uint16_t)(slot % VOCAB_SLOTS_PER_SECTOR) * VOCAB_SLOT_SIZE);
}

static uint16_t header_address(uint8_t bank) {
  return slot_address(bank, VOCAB_SLOTS_PER_BANK - 1u);
}

static bool generation_newer(uint8_t left, uint8_t right) {
  return (int8_t)(left - right) > 0;
}

static bool load_header(uint8_t bank, BankHeader __xdata *header) {
  return eeprom_record_load(header_address(bank), (uint8_t __xdata *)header, sizeof(*header))
         && header->magic0 == 'V' && header->magic1 == 'B'
         && header->count <= VOCAB_DATA_SLOTS;
}

static bool read_slot(uint8_t bank, uint8_t slot, Word __xdata *word) {
  if (!eeprom_record_load(slot_address(bank, slot), (uint8_t __xdata *)word, sizeof(*word))) {
    return false;
  }
  return word->spelling[VOCAB_WORD_LEN] == '\0'
         && word->part[VOCAB_PART_LEN] == '\0'
         && word->meaning[VOCAB_MEANING_LEN] == '\0';
}
#endif

void vocab_init(void) {
  memset(valid_slots, 0, sizeof(valid_slots));
  active_bank = 0;
  bank_generation = 0;
  dynamic_count = 0;
#ifndef WORD_TESTER_SIMULATOR
  {
    uint8_t bank;
    uint8_t slot;
    uint8_t chosen = 0;
    bool found = false;
    static __xdata BankHeader header;

    for (bank = 0; bank < VOCAB_BANK_COUNT; ++bank) {
      if (!load_header(bank, &header)) {
        continue;
      }
      if (!found || generation_newer(header.generation, bank_generation)) {
        found = true;
        chosen = bank;
        bank_generation = header.generation;
        dynamic_count = header.count;
        for (slot = 0; slot < sizeof(valid_slots); ++slot) {
          valid_slots[slot] = header.valid[slot];
        }
      }
    }
    if (found) {
      active_bank = chosen;
    } else {
      dynamic_count = 0;
      memset(valid_slots, 0, sizeof(valid_slots));
    }
  }
#endif
}

uint8_t vocab_dynamic_count(void) {
  return dynamic_count;
}

bool vocab_word_valid(const Word __xdata *word) {
  uint8_t index;

  /* spelling: 1..16 printable ASCII */
  for (index = 0; word->spelling[index]; ++index) {
    uint8_t value = (uint8_t)word->spelling[index];
    if (index == VOCAB_WORD_LEN || value < 0x21u || value > 0x7eu) {
      return false;
    }
  }
  if (index == 0) {
    return false;
  }
  /* part: 1..3 printable ASCII */
  for (index = 0; word->part[index]; ++index) {
    uint8_t value = (uint8_t)word->part[index];
    if (index == VOCAB_PART_LEN || value < 0x21u || value > 0x7eu) {
      return false;
    }
  }
  if (index == 0) {
    return false;
  }
  /* meaning: 1..20 bytes of printable ASCII or complete GB2312 pairs */
  index = 0;
  while (word->meaning[index]) {
    uint8_t value = (uint8_t)word->meaning[index];
    if (index == VOCAB_MEANING_LEN) {
      return false;
    }
    if (value < 0x80u) {
      if (value < 0x20u) {
        return false;
      }
      ++index;
    } else {
      uint8_t lead = value;
      uint8_t trail = (uint8_t)word->meaning[index + 1u];
      if (lead < 0xa1u || lead > 0xf7u || trail < 0xa1u || trail > 0xfeu) {
        return false;
      }
      if (index + 2u > VOCAB_MEANING_LEN) {
        return false;
      }
      index += 2u;
    }
  }
  return index != 0;
}

bool vocab_import_begin(uint8_t count) {
#ifndef WORD_TESTER_SIMULATOR
  uint8_t sector;

  if (count == 0 || count > VOCAB_DATA_SLOTS) {
    return false;
  }
  staging_bank = active_bank ^ 1u;
  for (sector = 0; sector < VOCAB_BANK_SECTORS; ++sector) {
    if (!eeprom_erase((uint16_t)(VOCAB_BANK_BASE
                                 + (uint16_t)staging_bank * VOCAB_BANK_BYTES
                                 + (uint16_t)sector * VOCAB_SECTOR_BYTES))) {
      return false;
    }
  }
  staging_count = count;
  staging_written = 0;
  memset(staged, 0, sizeof(staged));
  importing = true;
  return true;
#else
  (void)count;
  return false;
#endif
}

bool vocab_import_record(uint8_t index, const Word __xdata *word) {
#ifndef WORD_TESTER_SIMULATOR
  if (!importing || index >= staging_count) {
    return false;
  }
  if (!eeprom_record_save(slot_address(staging_bank, index), (const uint8_t __xdata *)word,
                          sizeof(*word))) {
    return false;
  }
  if (!(staged[index >> 3] & word_mask(index))) {
    staged[index >> 3] |= word_mask(index);
    ++staging_written;
  }
  return true;
#else
  (void)index;
  (void)word;
  return false;
#endif
}

bool vocab_import_commit(void) {
#ifndef WORD_TESTER_SIMULATOR
  static __xdata BankHeader header;

  if (!importing || staging_written != staging_count) {
    return false;
  }
  memset(&header, 0, sizeof(header));
  header.magic0 = 'V';
  header.magic1 = 'B';
  header.generation = (uint8_t)(bank_generation + 1u);
  header.count = staging_count;
  memcpy(header.valid, staged, sizeof(header.valid));
  if (!eeprom_record_save(header_address(staging_bank), (const uint8_t __xdata *)&header,
                          sizeof(header))) {
    return false;
  }
  active_bank = staging_bank;
  bank_generation = header.generation;
  dynamic_count = staging_count;
  memcpy(valid_slots, staged, sizeof(valid_slots));
  importing = false;
  /* Word ids changed, so the persisted error book no longer matches. */
  errors_clear();
  return true;
#else
  return false;
#endif
}

void vocab_import_abort(void) {
#ifndef WORD_TESTER_SIMULATOR
  importing = false;
#endif
}

static bool has_word(uint8_t id) {
  uint8_t slot;

  if (id < BUILTIN_COUNT) {
    return true;
  }
  slot = (uint8_t)(id - BUILTIN_COUNT);
  return slot < dynamic_count && slot < VOCAB_DATA_SLOTS
         && (valid_slots[slot >> 3] & word_mask(slot));
}

static bool read_word(uint8_t id, Word __xdata *word) {
  if (id < BUILTIN_COUNT) {
    *word = builtin_words[id];
    return true;
  }
#ifndef WORD_TESTER_SIMULATOR
  if (!has_word(id)) {
    return false;
  }
  return read_slot(active_bank, (uint8_t)(id - BUILTIN_COUNT), word);
#else
  (void)word;
  return false;
#endif
}

static uint8_t nth_id(const uint8_t *bitmap, uint8_t position) {
  uint8_t id;

  for (id = 0; id < VOCAB_CAPACITY; ++id) {
    if (bitmap[id >> 3] & word_mask(id)) {
      if (position == 0) {
        break;
      }
      --position;
    }
  }
  return id;
}

static uint8_t nth_selected(uint8_t position) {
  return nth_id(selection, position);
}

bool quiz_start(bool errors_only) {
  uint8_t id;

  memset(selection, 0, sizeof(selection));
  total = 0;
  for (id = 0; id < VOCAB_CAPACITY; ++id) {
    if (has_word(id) && (!errors_only || error_log_get(id))) {
      selection[id >> 3] |= word_mask(id);
      ++total;
    }
  }
  quiz_restart();
  return total != 0;
}

void quiz_restart(void) {
  uint8_t index;

  graded_count = 0;
  known_count = 0;
  for (index = 0; index < BITMAP_BYTES; ++index) {
    graded[index] = 0;
    misses[index] = 0;
  }
}

bool quiz_read(uint8_t position, Word __xdata *word) {
  return position < total && read_word(nth_selected(position), word);
}

void quiz_skip_to(uint8_t index) {
  uint8_t position;

  if (index > total) {
    index = total;
  }
  for (position = 0; position < index; ++position) {
    if (!(graded[position >> 3] & word_mask(position))) {
      graded[position >> 3] |= word_mask(position);
      ++graded_count;
      ++known_count;
    }
  }
}

bool quiz_answer_at(uint8_t position, bool known) {
  uint8_t id;

  if (position >= total) {
    return false;
  }
  if (graded[position >> 3] & word_mask(position)) {
    return false;
  }
  id = nth_selected(position);
  if (!error_log_set(id, !known)) {
    return false;
  }
  graded[position >> 3] |= word_mask(position);
  ++graded_count;
  if (known) {
    ++known_count;
  } else {
    misses[position >> 3] |= word_mask(position);
  }
  return true;
}

bool quiz_graded(uint8_t position) {
  return position < total && (graded[position >> 3] & word_mask(position));
}

bool quiz_missed(uint8_t position) {
  return quiz_graded(position) && (misses[position >> 3] & word_mask(position));
}

uint8_t quiz_next_position(void) {
  uint8_t position;

  for (position = 0; position < total; ++position) {
    if (!(graded[position >> 3] & word_mask(position))) {
      return position;
    }
  }
  return total;
}

uint8_t quiz_total(void) {
  return total;
}

uint8_t quiz_answered(void) {
  return graded_count;
}

uint8_t quiz_known(void) {
  return known_count;
}

uint8_t quiz_accuracy(void) {
  return graded_count ? (uint8_t)((known_count * 100u) / graded_count) : 0;
}

uint8_t errors_count(void) {
  uint8_t id;
  uint8_t count = 0;

  for (id = 0; id < VOCAB_CAPACITY; ++id) {
    if (has_word(id) && error_log_get(id)) {
      ++count;
    }
  }
  return count;
}

bool errors_start(void) {
  uint8_t id;

  memset(error_selection, 0, sizeof(error_selection));
  error_total = 0;
  for (id = 0; id < VOCAB_CAPACITY; ++id) {
    if (has_word(id) && error_log_get(id)) {
      error_selection[id >> 3] |= word_mask(id);
      ++error_total;
    }
  }
  return error_total != 0;
}

bool errors_read(uint8_t ordinal, Word __xdata *word) {
  if (ordinal >= error_total) {
    return false;
  }
  return read_word(nth_id(error_selection, ordinal), word);
}

bool errors_remove(uint8_t ordinal) {
  uint8_t id;

  if (ordinal >= error_total) {
    return false;
  }
  id = nth_id(error_selection, ordinal);
  if (!error_log_set(id, false)) {
    return false;
  }
  /* Rebuild the snapshot; an empty book is a valid result. */
  errors_start();
  return true;
}

bool errors_clear(void) {
  memset(error_selection, 0, sizeof(error_selection));
  error_total = 0;
  return error_log_clear_all();
}
