/* Feed a binary frame dump (tools/vocab_import.py --dry-run FILE) through the
 * real firmware parser on the PC and report every reply.
 *
 * Build/run: make framecheck FRAMES=/tmp/frames.bin
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "error_log.h"
#include "serial_vocab.h"
#include "vocab.h"

extern void host_flash_reset(void);
extern void host_feed(const uint8_t *data, size_t length);
extern void host_clear_tx(void);
extern const uint8_t *host_tx(size_t *length);

static const char *reason_name(uint8_t code) {
  switch (code) {
  case 'F': return "format";
  case 'N': return "no room";
  case 'S': return "save failed";
  case 'T': return "sequence";
  case 'A': return "no import";
  default: return "?";
  }
}

int main(int argc, char **argv) {
  uint8_t buffer[128];
  size_t length;
  size_t offset = 0;
  FILE *file;

  if (argc < 2) {
    printf("usage: %s frames.bin\n", argv[0]);
    return 2;
  }
  file = fopen(argv[1], "rb");
  if (!file) {
    printf("cannot open %s\n", argv[1]);
    return 2;
  }
  host_flash_reset();
  error_log_init();
  vocab_init();
  serial_vocab_init();

  while ((length = fread(buffer, 1, sizeof(buffer), file)) > 0) {
    size_t index;

    for (index = 0; index < length; ++index) {
      size_t reply_length;
      const uint8_t *reply;

      host_clear_tx();
      host_feed(&buffer[index], 1);
      serial_vocab_poll();
      ++offset;
      reply = host_tx(&reply_length);
      if (reply_length == 0) {
        continue;
      }
      if (reply[0] == 0x06) {
        printf("byte %4u: ACK\n", (unsigned)offset);
      } else if (reply[0] == 0x15) {
        printf("byte %4u: NAK %s\n", (unsigned)offset,
               reply_length > 1 ? reason_name(reply[1]) : "(no reason)");
      } else {
        printf("byte %4u: unknown reply 0x%02X\n", (unsigned)offset, reply[0]);
      }
    }
  }
  fclose(file);

  printf("import state=%u received=%u/%u\n", (unsigned)serial_vocab_state(),
         serial_vocab_received(), serial_vocab_total());
  if (quiz_start(false)) {
    printf("quiz_total=%u (built in + imported)\n", quiz_total());
    Word __xdata word;
    uint8_t position;
    for (position = 0; position < quiz_total(); ++position) {
      if (quiz_read(position, &word)) {
        printf("  %2u: %s / %s\n", position, word.spelling, word.part);
      }
    }
  }
  return 0;
}
