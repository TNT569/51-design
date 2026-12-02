#include "display.h"

#include <stdint.h>

#include "common.h"
#include "lcd12864.h"
#include "memspace.h"

static BUFFER_SPACE uint8_t line[DISPLAY_COLS];

#ifndef WORD_TESTER_NO_XRAM
/* Changed-row detection needs 64 bytes; only the STC parts have the AUXRAM for
 * it, so the AT89C52 build rewrites whole rows instead. */
static __xdata uint8_t shadow[DISPLAY_ROWS][DISPLAY_COLS];
static uint8_t valid_rows;
#endif

static void flush_row(uint8_t row) {
#ifndef WORD_TESTER_NO_XRAM
  uint8_t column;
  uint8_t changed = 0;

  if (!(valid_rows & (uint8_t)(1u << row))) {
    changed = 1;
  } else {
    for (column = 0; column < DISPLAY_COLS; ++column) {
      if (shadow[row][column] != line[column]) {
        changed = 1;
        break;
      }
    }
  }
  if (!changed) {
    return;
  }
#endif
  lcd_set_line(row);
  lcd_write_row(line);
#ifndef WORD_TESTER_NO_XRAM
  for (column = 0; column < DISPLAY_COLS; ++column) {
    shadow[row][column] = line[column];
  }
  valid_rows |= (uint8_t)(1u << row);
#endif
}

void display_row_bytes(uint8_t row, const uint8_t BUFFER_SPACE *bytes,
                       uint8_t length) {
  uint8_t column = 0;
  uint8_t index = 0;

  if (row >= DISPLAY_ROWS) {
    return;
  }
  /* The ST7920 only decodes a full-width pair when its lead byte sits on an even
   * DDRAM address; at an odd address it shows a blank and every following byte
   * re-pairs, which turns the rest of the row into garbage. Insert one space
   * before such a character. */
  while (index < length && column < DISPLAY_COLS) {
    uint8_t value = bytes[index];

    if (value >= 0x81u) {
      if ((column & 1u) && column + 1u < DISPLAY_COLS) {
        line[column++] = (uint8_t)' ';
      }
      if (column + 2u > DISPLAY_COLS) {
        break;
      }
      line[column++] = value;
      line[column++] = bytes[index + 1u];
      index += 2u;
    } else {
      line[column++] = value;
      ++index;
    }
  }
  while (column < DISPLAY_COLS) {
    line[column++] = (uint8_t)' ';
  }
  flush_row(row);
}

void display_invalidate(void) {
#ifndef WORD_TESTER_NO_XRAM
  valid_rows = 0;
#endif
}
