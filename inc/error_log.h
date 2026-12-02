#ifndef ERROR_LOG_H
#define ERROR_LOG_H

#include <stdbool.h>
#include <stdint.h>

#define ERROR_LOG_CAPACITY 48u

void error_log_init(void);
bool error_log_get(uint8_t id);
bool error_log_set(uint8_t id, bool missed);
bool error_log_clear_all(void);

/* The active word bank and its word count ride in the same 12-byte state
 * record as the error bitmap, so selecting a freshly imported bank costs
 * exactly one append and no extra storage. */
void library_state(uint8_t *bank, uint8_t *count);
bool library_commit(uint8_t bank, uint8_t count);

#endif
