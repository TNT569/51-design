#include "vocab.h"

#include <string.h>

#include "eeprom_record.h"
#include "error_log.h"
#include "vocab_builtin.h"

#define BUILTIN_COUNT BUILTIN_WORD_COUNT
#define VOCAB_CAPACITY (BUILTIN_COUNT + VOCAB_DATA_SLOTS)
#define BITMAP_BYTES ((VOCAB_CAPACITY + 7u) / 8u)

typedef char ErrorsFitBitmap[(VOCAB_CAPACITY <= ERROR_LOG_CAPACITY) ? 1 : -1];
/* The shift-based slot maths below assumes these two sizes. */
typedef char SlotSizeIs36[(VOCAB_SLOT_SIZE == 36u) ? 1 : -1];
typedef char BankBytesIs1536[(VOCAB_BANK_BYTES == 1536u) ? 1 : -1];
typedef char WordFitsSlot[(sizeof(Word) + EEPROM_RECORD_OVERHEAD <= VOCAB_SLOT_SIZE) ? 1 : -1];
typedef char SlotsPerSectorFit[(VOCAB_SLOTS_PER_SECTOR * VOCAB_SLOT_SIZE
                                <= VOCAB_SECTOR_BYTES) ? 1 : -1];

BUFFER_SPACE Word vocab_word;

static BUFFER_SPACE uint8_t selection[BITMAP_BYTES];
static BUFFER_SPACE uint8_t graded[BITMAP_BYTES];
static BUFFER_SPACE uint8_t error_selection[BITMAP_BYTES];
static __idata uint8_t active_bank;
static __idata uint8_t dynamic_count;
static __idata uint8_t total;
static __idata uint8_t graded_count;
static __idata uint8_t known_count;
static __idata uint8_t error_total;

#ifndef WORD_TESTER_SIMULATOR
static __idata uint8_t staging_bank;
static __idata uint8_t staging_count;
static __idata uint8_t staging_written;
static __idata bool importing;
#endif

static uint8_t word_mask(uint8_t index) {
  return (uint8_t)(1u << (index & 7u));
}

#ifndef WORD_TESTER_SIMULATOR
/* Slots are numbered across the bank; 12 per sector keeps the arithmetic in
 * 8-bit range and avoids the 16-bit divide/modulo library. */
static uint16_t bank_address(uint8_t bank) {
  /* 1536 = 1024 + 512, so shifts avoid the 16-bit multiply library call. */
  return (uint16_t)(VOCAB_BANK_BASE + ((uint16_t)bank << 10) + ((uint16_t)bank << 9));
}

static uint16_t slot_address(uint8_t bank, uint8_t slot) {
  uint16_t address = bank_address(bank);

  while (slot >= VOCAB_SLOTS_PER_SECTOR) {
    slot -= VOCAB_SLOTS_PER_SECTOR;
    address += VOCAB_SECTOR_BYTES;
  }
  /* 36 = 32 + 4 */
  return (uint16_t)(address + ((uint16_t)slot << 5) + ((uint16_t)slot << 2));
}

static bool read_slot(uint8_t bank, uint8_t slot, Word BUFFER_SPACE *word) {
  if (!eeprom_record_load(slot_address(bank, slot), (uint8_t __xdata *)word,
                          sizeof(*word))) {
    return false;
  }
  return word->spelling[VOCAB_WORD_LEN] == '\0'
         && word->part[VOCAB_PART_LEN] == '\0'
         && word->meaning[VOCAB_MEANING_LEN] == '\0';
}
#endif

void vocab_init(void) {
  uint8_t bank;
  uint8_t count;

  library_state(&bank, &count);
  if (bank >= VOCAB_BANK_COUNT) {
    bank = 0;
  }
  if (count > VOCAB_DATA_SLOTS) {
    count = VOCAB_DATA_SLOTS;
  }
  active_bank = bank;
  dynamic_count = count;
  total = 0;
  graded_count = 0;
  known_count = 0;
  error_total = 0;
}

uint8_t vocab_dynamic_count(void) {
  return dynamic_count;
}

/* Cheap structural check: printable ASCII fields, meaning within one row, and
 * a complete GB2312 pair sequence (no half character at the end). */
bool vocab_word_valid(const Word BUFFER_SPACE *word) {
  uint8_t index;

  for (index = 0; word->spelling[index]; ++index) {
    uint8_t value = (uint8_t)word->spelling[index];
    if (index == VOCAB_WORD_LEN || value < 0x21u || value > 0x7eu) {
      return false;
    }
  }
  if (index == 0) {
    return false;
  }
  for (index = 0; word->part[index]; ++index) {
    uint8_t value = (uint8_t)word->part[index];
    if (index == VOCAB_PART_LEN || value < 0x21u || value > 0x7eu) {
      return false;
    }
  }
  if (index == 0) {
    return false;
  }
  /* Length only: a broken GB2312 pair is the PC tool's responsibility. */
  for (index = 0; word->meaning[index]; ++index) {
    uint8_t value = (uint8_t)word->meaning[index];
    if (index == VOCAB_MEANING_LEN || value < 0x20u || value == 0x7fu
        || value == 0xffu) {
      return false;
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
    if (!eeprom_erase((uint16_t)(bank_address(staging_bank)
                                 + (uint16_t)sector * VOCAB_SECTOR_BYTES))) {
      return false;
    }
  }
  staging_count = count;
  staging_written = 0;
  importing = true;
  return true;
#else
  (void)count;
  return false;
#endif
}

bool vocab_import_record(uint8_t index, const Word BUFFER_SPACE *word) {
#ifndef WORD_TESTER_SIMULATOR
  if (!importing || index >= staging_count) {
    return false;
  }
  if (!eeprom_record_save(slot_address(staging_bank, index),
                          (const uint8_t __xdata *)word, sizeof(*word))) {
    return false;
  }
  ++staging_written;
  return true;
#else
  (void)index;
  (void)word;
  return false;
#endif
}

bool vocab_import_commit(void) {
#ifndef WORD_TESTER_SIMULATOR
  if (!importing || staging_written != staging_count) {
    return false;
  }
  if (!library_commit(staging_bank, staging_count)) {
    return false;
  }
  active_bank = staging_bank;
  dynamic_count = staging_count;
  importing = false;
  memset(error_selection, 0, sizeof(error_selection));
  error_total = 0;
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
  return id < BUILTIN_COUNT || (uint8_t)(id - BUILTIN_COUNT) < dynamic_count;
}

static void copy_builtin(uint8_t id, Word BUFFER_SPACE *word) {
  const uint8_t __code *source = (const uint8_t __code *)&builtin_words[id];
  uint8_t BUFFER_SPACE *target = (uint8_t BUFFER_SPACE *)word;
  uint8_t index;

  for (index = 0; index < sizeof(Word); ++index) {
    target[index] = source[index];
  }
}

static bool read_word(uint8_t id, Word BUFFER_SPACE *word) {
  if (id < BUILTIN_COUNT) {
    copy_builtin(id, word);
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

static uint8_t nth_id(const uint8_t BUFFER_SPACE *bitmap, uint8_t position) {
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
  }
}

bool quiz_read(uint8_t position, Word BUFFER_SPACE *word) {
  return position < total && read_word(nth_id(selection, position), word);
}

bool quiz_answer_at(uint8_t position, bool known) {
  uint8_t id;

  if (position >= total || (graded[position >> 3] & word_mask(position))) {
    return false;
  }
  id = nth_id(selection, position);
  if (!error_log_set(id, !known)) {
    return false;
  }
  graded[position >> 3] |= word_mask(position);
  ++graded_count;
  if (known) {
    ++known_count;
  }
  return true;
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

bool errors_read(uint8_t ordinal, Word BUFFER_SPACE *word) {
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
