#include "serial_vocab.h"

#include <stdint.h>
#include <string.h>

#include "uart.h"
#include "vocab.h"

#define FRAME_START 0xa5u
#define FRAME_HELLO 0x01u
#define FRAME_BEGIN 0x02u
#define FRAME_RECORD 0x03u
#define FRAME_END 0x04u
#define FRAME_ABORT 0x05u

#define REPLY_ACK 0x06u
#define REPLY_NAK 0x15u

#define NAK_FORMAT 'F'
#define NAK_CRC 'C'
#define NAK_FULL 'N'
#define NAK_SAVE 'S'
#define NAK_SEQUENCE 'T'
#define NAK_STATE 'A'

#define RECORD_PAYLOAD (2u + sizeof(Word))

typedef enum {
  PARSER_IDLE,
  PARSER_TYPE,
  PARSER_LENGTH,
  PARSER_PAYLOAD,
  PARSER_CRC_LO,
  PARSER_CRC_HI
} ParserState;

static __idata ParserState parser;
static __idata uint8_t frame_type;
static __idata uint8_t frame_length;
static __idata uint8_t payload_index;
static __idata uint16_t frame_crc;
static __idata uint16_t expected_crc;

static __xdata uint8_t incoming_index[2];

static __idata uint8_t import_state;
static __idata uint8_t import_total;
static __idata uint8_t import_received;
static __xdata uint8_t import_seen[4];

static uint8_t bit_mask(uint8_t index) {
  return (uint8_t)(1u << (index & 7u));
}

static uint16_t crc_update(uint16_t crc, uint8_t value) {
  uint8_t bit;

  crc ^= (uint16_t)value << 8;
  for (bit = 0; bit < 8u; ++bit) {
    crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ 0x1021u)
                          : (uint16_t)(crc << 1);
  }
  return crc;
}

static void reply_ack(void) {
  uart_write_byte(REPLY_ACK);
}

static void reply_nak(uint8_t reason) {
  uart_write_byte(REPLY_NAK);
  uart_write_byte(reason);
}

static void reset_parser(void) {
  parser = PARSER_IDLE;
  frame_type = 0;
  frame_length = 0;
  payload_index = 0;
  frame_crc = 0xffffu;
  expected_crc = 0;
}

static void store_payload(uint8_t value) {
  if (frame_type == FRAME_RECORD) {
    if (payload_index < 2u) {
      incoming_index[payload_index] = value;
    } else if ((uint16_t)(payload_index - 2u) < sizeof(vocab_word)) {
      ((uint8_t *)&vocab_word)[payload_index - 2u] = value;
    }
  } else if (frame_type == FRAME_BEGIN && payload_index < 2u) {
    incoming_index[payload_index] = value;
  }
}

static void handle_frame(void) {
  switch (frame_type) {
  case FRAME_HELLO: {
    if (frame_length != 0u) {
      reply_nak(NAK_FORMAT);
      return;
    }
    reply_ack();
    return;
  }
  case FRAME_BEGIN: {
    uint8_t count;

    if (frame_length != 2u) {
      reply_nak(NAK_FORMAT);
      return;
    }
    count = incoming_index[0];
    if (count == 0u || count > VOCAB_DATA_SLOTS) {
      reply_nak(NAK_FULL);
      return;
    }
    if (!vocab_import_begin(count)) {
      reply_nak(NAK_SAVE);
      return;
    }
    import_total = count;
    import_received = 0;
    memset(import_seen, 0, sizeof(import_seen));
    import_state = IMPORT_RECEIVING;
    reply_ack();
    return;
  }
  case FRAME_RECORD: {
    uint8_t index;

    if (import_state != IMPORT_RECEIVING) {
      reply_nak(NAK_STATE);
      return;
    }
    if (frame_length != RECORD_PAYLOAD) {
      reply_nak(NAK_FORMAT);
      return;
    }
    index = incoming_index[0];
    if (index >= import_total) {
      reply_nak(NAK_SEQUENCE);
      return;
    }
    if (!vocab_word_valid(&vocab_word)) {
      reply_nak(NAK_FORMAT);
      return;
    }
    if (!vocab_import_record(index, &vocab_word)) {
      reply_nak(NAK_SAVE);
      return;
    }
    if (!(import_seen[index >> 3] & bit_mask(index))) {
      import_seen[index >> 3] |= bit_mask(index);
      ++import_received;
    }
    reply_ack();
    return;
  }
  case FRAME_END:
    if (import_state != IMPORT_RECEIVING) {
      reply_nak(NAK_STATE);
      return;
    }
    if (frame_length != 0u) {
      reply_nak(NAK_FORMAT);
      return;
    }
    if (import_received != import_total) {
      reply_nak(NAK_SEQUENCE);
      return;
    }
    if (!vocab_import_commit()) {
      import_state = IMPORT_FAILED;
      reply_nak(NAK_SAVE);
      return;
    }
    import_state = IMPORT_DONE;
    reply_ack();
    return;
  case FRAME_ABORT:
    vocab_import_abort();
    import_state = IMPORT_IDLE;
    reply_ack();
    return;
  default:
    reply_nak(NAK_FORMAT);
    return;
  }
}

static void feed(uint8_t value) {
  switch (parser) {
  case PARSER_IDLE:
    if (value == FRAME_START) {
      parser = PARSER_TYPE;
    }
    break;
  case PARSER_TYPE:
    frame_type = value;
    frame_crc = crc_update(0xffffu, value);
    parser = PARSER_LENGTH;
    break;
  case PARSER_LENGTH:
    frame_length = value;
    frame_crc = crc_update(frame_crc, value);
    payload_index = 0;
    parser = frame_length ? PARSER_PAYLOAD : PARSER_CRC_LO;
    break;
  case PARSER_PAYLOAD:
    store_payload(value);
    frame_crc = crc_update(frame_crc, value);
    ++payload_index;
    if (payload_index == frame_length) {
      parser = PARSER_CRC_LO;
    }
    break;
  case PARSER_CRC_LO:
    expected_crc = value;
    parser = PARSER_CRC_HI;
    break;
  case PARSER_CRC_HI:
  default:
    expected_crc |= (uint16_t)((uint16_t)value << 8);
    parser = PARSER_IDLE;
    if (expected_crc != frame_crc) {
      reply_nak(NAK_CRC);
    } else {
      handle_frame();
    }
    break;
  }
}

void serial_vocab_init(void) {
  reset_parser();
  import_state = IMPORT_IDLE;
  import_total = 0;
  import_received = 0;
  memset(import_seen, 0, sizeof(import_seen));
}

void serial_vocab_poll(void) {
  int value = uart_read();

  while (value != UART_RX_EMPTY) {
    if (value == UART_RX_OVERFLOW) {
      vocab_import_abort();
      import_state = IMPORT_FAILED;
      reset_parser();
      reply_nak(NAK_FORMAT);
    } else {
      feed((uint8_t)value);
    }
    value = uart_read();
  }
}

void serial_vocab_cancel(void) {
  vocab_import_abort();
  import_state = IMPORT_IDLE;
  reset_parser();
  uart_flush();
}

ImportState serial_vocab_state(void) {
  return (ImportState)import_state;
}

uint8_t serial_vocab_total(void) {
  return import_total;
}

uint8_t serial_vocab_received(void) {
  return import_received;
}
