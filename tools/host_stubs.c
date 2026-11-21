/* Host stand-ins for the STC IAP flash and the UART, used by `make hosttest`. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "iap_eeprom.h"
#include "uart.h"

static uint8_t cells[EEPROM_SIZE];

uint8_t eeprom_read(uint16_t address) {
  if (address < EEPROM_BASE || address >= EEPROM_END) {
    return EEPROM_ERASED;
  }
  return cells[address - EEPROM_BASE];
}

bool eeprom_program(uint16_t address, uint8_t value) {
  uint8_t *cell;

  if (address < EEPROM_BASE || address >= EEPROM_END) {
    return false;
  }
  cell = &cells[address - EEPROM_BASE];
  if (*cell != EEPROM_ERASED) {
    return false;
  }
  /* Programming can only clear bits. */
  *cell &= value;
  return true;
}

bool eeprom_erase(uint16_t address) {
  if (address < EEPROM_BASE || address >= EEPROM_END
      || (address & (EEPROM_SECTOR_SIZE - 1u))) {
    return false;
  }
  memset(&cells[address - EEPROM_BASE], EEPROM_ERASED, EEPROM_SECTOR_SIZE);
  return true;
}

void host_flash_reset(void) {
  memset(cells, EEPROM_ERASED, sizeof(cells));
}

#define RX_CAPACITY 1024u
#define TX_CAPACITY 256u

static uint8_t rx[RX_CAPACITY];
static size_t rx_head;
static size_t rx_tail;
static uint8_t tx[TX_CAPACITY];
static size_t tx_length;

void host_feed(const uint8_t *data, size_t length) {
  for (size_t index = 0; index < length; ++index) {
    rx[rx_head++ % RX_CAPACITY] = data[index];
  }
}

void host_clear_tx(void) {
  tx_length = 0;
}

const uint8_t *host_tx(size_t *length) {
  *length = tx_length;
  return tx;
}

int uart_read(void) {
  if (rx_tail == rx_head) {
    return UART_RX_EMPTY;
  }
  return rx[rx_tail++ % RX_CAPACITY];
}

void uart_write_byte(uint8_t value) {
  if (tx_length < sizeof(tx)) {
    tx[tx_length++] = value;
  }
}

void uart_write(const char *text) {
  while (*text) {
    uart_write_byte((uint8_t)*text++);
  }
}

void uart_flush(void) {
  rx_tail = rx_head;
}
