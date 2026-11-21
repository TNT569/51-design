#include "display.h"

#include <stdint.h>

#include "common.h"
#include "lcd12864.h"

static __xdata uint8_t shadow[DISPLAY_ROWS][DISPLAY_COLS];
static __xdata uint8_t line[DISPLAY_COLS];
static __idata uint8_t valid_rows;

static void flush_row(uint8_t row) {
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
  lcd_set_line(row);
  lcd_write_row(line);
  for (column = 0; column < DISPLAY_COLS; ++column) {
    shadow[row][column] = line[column];
  }
  valid_rows |= (uint8_t)(1u << row);
}

void display_row_bytes(uint8_t row, const uint8_t __xdata *bytes, uint8_t length) {
  uint8_t column;

  if (row >= DISPLAY_ROWS) {
    return;
  }
  if (length > DISPLAY_COLS) {
    length = DISPLAY_COLS;
  }
  for (column = 0; column < length; ++column) {
    line[column] = bytes[column];
  }
  while (column < DISPLAY_COLS) {
    line[column++] = (uint8_t)' ';
  }
  flush_row(row);
}

void display_invalidate(void) {
  valid_rows = 0;
}
