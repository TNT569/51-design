#ifndef SERIAL_VOCAB_H
#define SERIAL_VOCAB_H

#include <stdint.h>

typedef enum {
  IMPORT_IDLE = 0,
  IMPORT_RECEIVING,
  IMPORT_DONE,
  IMPORT_FAILED
} ImportState;

void serial_vocab_init(void);
void serial_vocab_poll(void);
void serial_vocab_cancel(void);
ImportState serial_vocab_state(void);
uint8_t serial_vocab_total(void);
uint8_t serial_vocab_received(void);

#endif
