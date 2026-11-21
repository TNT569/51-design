#ifndef VOCAB_H
#define VOCAB_H

#include <stdbool.h>
#include <stdint.h>

#define VOCAB_WORD_LEN 16
#define VOCAB_PART_LEN 3
#define VOCAB_MEANING_LEN 20

typedef struct {
  char spelling[VOCAB_WORD_LEN + 1];
  char part[VOCAB_PART_LEN + 1];
  char meaning[VOCAB_MEANING_LEN + 1];
} Word;

/* Dynamic library layout: 46-byte records, 11 per 512-byte sector, three
 * sectors per bank, two banks (active + staging for atomic import). */
#define VOCAB_SECTOR_BYTES 512u
#define VOCAB_SLOT_SIZE 46u
#define VOCAB_SLOTS_PER_SECTOR (VOCAB_SECTOR_BYTES / VOCAB_SLOT_SIZE)
#define VOCAB_SLOTS_PER_BANK 33u
#define VOCAB_DATA_SLOTS 32u
#define VOCAB_BANK_COUNT 2u

/* Shared XRAM scratch: the serial importer fills it while no quiz word is on
 * screen, so the two 42-byte Word buffers do not both need XRAM. */
extern __xdata Word vocab_word;

void vocab_init(void);
bool vocab_word_valid(const Word __xdata *word);
uint8_t vocab_dynamic_count(void);

/* Staged import: every record goes to the inactive bank; commit writes the
 * bank header, which is the only commit point. Abort or power loss keeps the old bank. */
bool vocab_import_begin(uint8_t count);
bool vocab_import_record(uint8_t index, const Word __xdata *word);
bool vocab_import_commit(void);
void vocab_import_abort(void);

/* Quiz over the current selection (built in words plus the active bank). */
bool quiz_start(bool errors_only);
void quiz_restart(void);
bool quiz_read(uint8_t position, Word __xdata *word);
/* Resume: treat the words before index as already graded (known). */
void quiz_skip_to(uint8_t index);
bool quiz_answer_at(uint8_t position, bool known);
bool quiz_graded(uint8_t position);
bool quiz_missed(uint8_t position);
uint8_t quiz_next_position(void);
uint8_t quiz_total(void);
uint8_t quiz_answered(void);
uint8_t quiz_known(void);
uint8_t quiz_accuracy(void);

/* Error book, addressed by display ordinal. */
uint8_t errors_count(void);
bool errors_start(void);
bool errors_read(uint8_t ordinal, Word __xdata *word);
bool errors_remove(uint8_t ordinal);
bool errors_clear(void);

#endif
