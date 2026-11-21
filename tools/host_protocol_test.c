/* Host test for the A5 frame import protocol and the two-bank commit logic.
 * Built by `make hosttest`; runs on the PC, no hardware required. */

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

#define HELLO 0x01u
#define BEGIN 0x02u
#define RECORD 0x03u
#define END 0x04u
#define ABORT 0x05u
#define ACK 0x06u
#define NAK 0x15u

static int failures;

static void check(bool condition, const char *message) {
  if (!condition) {
    printf("FAIL: %s\n", message);
    ++failures;
  }
}

static uint16_t crc16(const uint8_t *data, size_t length) {
  uint16_t crc = 0xffffu;

  for (size_t index = 0; index < length; ++index) {
    crc ^= (uint16_t)data[index] << 8;
    for (uint8_t bit = 0; bit < 8u; ++bit) {
      crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ 0x1021u)
                            : (uint16_t)(crc << 1);
    }
  }
  return crc;
}

static size_t make_frame(uint8_t *out, uint8_t type, const uint8_t *payload,
                         uint8_t length) {
  uint16_t crc;
  size_t used = 0;

  out[used++] = 0xa5u;
  out[used++] = type;
  out[used++] = length;
  if (length) {
    memcpy(out + used, payload, length);
    used += length;
  }
  crc = crc16(out + 1, used - 1);
  out[used++] = (uint8_t)crc;
  out[used++] = (uint8_t)(crc >> 8);
  return used;
}

static uint8_t reply_byte(void) {
  size_t length;
  const uint8_t *data = host_tx(&length);

  return length ? data[0] : 0xffu;
}

/* Returns the first reply byte; afterwards any NAK reason is still available. */
static uint8_t send(uint8_t type, const uint8_t *payload, uint8_t length) {
  uint8_t frame[128];
  size_t size = make_frame(frame, type, payload, length);

  host_clear_tx();
  host_feed(frame, size);
  serial_vocab_poll();
  return reply_byte();
}

static void word_payload(uint8_t *out, uint8_t index, const char *spelling,
                         const char *part, const uint8_t *meaning,
                         uint8_t meaning_length) {
  memset(out, 0, 44);
  out[0] = index;
  out[1] = 0;
  memcpy(out + 2, spelling, strlen(spelling));
  memcpy(out + 2 + 17, part, strlen(part));
  memcpy(out + 2 + 17 + 4, meaning, meaning_length);
}

static bool has_word(const char *spelling) {
  Word word;

  for (uint8_t position = 0; position < quiz_total(); ++position) {
    if (quiz_read(position, &word) && strcmp(word.spelling, spelling) == 0) {
      return true;
    }
  }
  return false;
}

int main(void) {
  uint8_t payload[64];
  uint8_t begin[2] = {2, 0};
  const uint8_t alpha[] = {0xb0, 0xa2, 0xb6, 0xfb, 0xb7, 0xa8}; /* GB2312 */
  const uint8_t beta[] = {0xb1, 0xb4, 0xcb, 0xfe};
  const uint8_t gamma[] = {0xb8, 0xc3}; /* 该 */

  host_flash_reset();
  error_log_init();
  vocab_init();
  serial_vocab_init();
  check(quiz_start(false), "built in words load");
  check(quiz_total() == 12u, "12 built in words");
  check(!has_word("alpha"), "alpha absent before import");

  check(send(HELLO, NULL, 0) == ACK, "HELLO acknowledged");
  check(send(BEGIN, begin, 2) == ACK, "BEGIN acknowledged");
  word_payload(payload, 0, "alpha", "n.", alpha, sizeof(alpha));
  check(send(RECORD, payload, 44) == ACK, "first record acknowledged");
  word_payload(payload, 1, "beta", "n.", beta, sizeof(beta));
  check(send(RECORD, payload, 44) == ACK, "second record acknowledged");
  check(send(END, NULL, 0) == ACK, "END committed");

  check(quiz_start(false), "quiz after import");
  check(quiz_total() == 14u, "two imported words visible");
  check(has_word("alpha"), "alpha imported");
  check(has_word("beta"), "beta imported");
  check(serial_vocab_state() == IMPORT_DONE, "import state done");

  /* A corrupt frame is rejected with a CRC NAK. */
  {
    uint8_t frame[16];
    size_t size = make_frame(frame, HELLO, NULL, 0);

    frame[size - 1] ^= 0x5au;
    host_clear_tx();
    host_feed(frame, size);
    serial_vocab_poll();
    check(reply_byte() == NAK, "bad crc gets NAK");
  }
  /* More words than slots is refused before erasing anything. */
  begin[0] = VOCAB_DATA_SLOTS + 1u;
  host_clear_tx();
  {
    uint8_t frame[16];
    size_t size = make_frame(frame, BEGIN, begin, 2);

    host_feed(frame, size);
    serial_vocab_poll();
    check(reply_byte() == NAK, "over-capacity BEGIN gets NAK");
    check(host_tx(&size) && size == 2, "NAK carries a reason byte");
  }
  /* An aborted import must leave the committed library untouched. */
  begin[0] = 1;
  check(send(BEGIN, begin, 2) == ACK, "second BEGIN acknowledged");
  word_payload(payload, 0, "gamma", "n.", gamma, sizeof(gamma));
  check(send(RECORD, payload, 44) == ACK, "staging record acknowledged");
  check(send(ABORT, NULL, 0) == ACK, "ABORT acknowledged");
  vocab_init();
  check(quiz_start(false), "quiz after aborted import");
  check(quiz_total() == 14u, "committed library survives ABORT");
  check(!has_word("gamma"), "aborted staging bank is not active");

  /* Missing records are refused at END. */
  begin[0] = 2;
  check(send(BEGIN, begin, 2) == ACK, "third BEGIN acknowledged");
  check(send(END, NULL, 0) == NAK, "incomplete import gets NAK");

  if (failures) {
    printf("%d check(s) failed\n", failures);
    return 1;
  }
  printf("protocol, staging bank and commit checks passed\n");
  return 0;
}
