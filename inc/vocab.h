#ifndef VOCAB_H
#define VOCAB_H

#include <stdbool.h>
#include <stdint.h>

#include "iap_eeprom.h"
#include "memspace.h"

#define VOCAB_WORD_LEN 16
#define VOCAB_PART_LEN 3
/* Meaning is capped at 12 bytes (6 Chinese characters) to keep 34-byte words in
 * 36-byte slots: that gives 14 slots per sector and room for 10 built-in words
 * without growing flash. */
#define VOCAB_MEANING_LEN 12

typedef struct {
  char spelling[VOCAB_WORD_LEN + 1];
  char part[VOCAB_PART_LEN + 1];
  char meaning[VOCAB_MEANING_LEN + 1];
} Word;

/* 36-byte slots, 14 per 512-byte sector, three sectors per bank = 42 physical
 * slots. The error bitmap (48 bits) is the real capacity limit, so only 38 are
 * usable: 10 built-in + 38 imported = 48. Records never straddle a sector. */
#define VOCAB_SECTOR_BYTES 512u
#define VOCAB_SLOT_SIZE 36u
#define VOCAB_SLOTS_PER_SECTOR (VOCAB_SECTOR_BYTES / VOCAB_SLOT_SIZE)
#define VOCAB_SLOTS_PER_BANK 42u
#define VOCAB_DATA_SLOTS 38u
#define VOCAB_BANK_COUNT 2u
#define VOCAB_BANK_SECTORS (VOCAB_SLOTS_PER_BANK / VOCAB_SLOTS_PER_SECTOR)
#define VOCAB_BANK_BYTES (VOCAB_BANK_SECTORS * VOCAB_SECTOR_BYTES)
#define VOCAB_BANK_BASE (EEPROM_BASE + 0x400u)

/* Shared XRAM scratch: the importer fills it while no quiz word is on screen. */
extern BUFFER_SPACE Word vocab_word;

void vocab_init(void);
uint8_t vocab_dynamic_count(void);
bool vocab_word_valid(const Word BUFFER_SPACE *word);

/* Staged import: records go to the inactive bank; the library_commit() state
 * record is the only commit point, so a failed import keeps the old library. */
bool vocab_import_begin(uint8_t count);
bool vocab_import_record(uint8_t index, const Word BUFFER_SPACE *word);
bool vocab_import_commit(void);
void vocab_import_abort(void);

bool quiz_start(bool errors_only);
void quiz_restart(void);
bool quiz_read(uint8_t position, Word BUFFER_SPACE *word);
bool quiz_answer_at(uint8_t position, bool known);
uint8_t quiz_next_position(void);
uint8_t quiz_total(void);
uint8_t quiz_answered(void);
uint8_t quiz_known(void);
uint8_t quiz_accuracy(void);

/* Error book, addressed by display ordinal. */
uint8_t errors_count(void);
bool errors_start(void);
bool errors_read(uint8_t ordinal, Word BUFFER_SPACE *word);
bool errors_remove(uint8_t ordinal);
bool errors_clear(void);

#endif
