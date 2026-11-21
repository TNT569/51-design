/* Panel smoke test: the real ST7920 driver only, no keys, no EEPROM, no UART.
 * Build with `make lcdtest` and flash build/lcdtest.hex.
 *
 * If this shows text, the wiring, PSB strap and the driver are fine and any
 * blank screen with the full firmware is a storage/boot problem (or the wrong
 * hex file was flashed). */

#include <stdint.h>

#include "lcd12864.h"

/* Loop-based delays: accuracy does not matter here, only that SCLK is slow
 * enough. The full firmware uses the Timer1 tick delays from timer.c.
 * (timer.h is deliberately not included: its interrupt prototype would pull the
 * Timer0 vector into this tiny image.) */
void timer_delay_ticks(uint16_t ticks) {
  while (ticks--) {
    __asm nop __endasm;
    __asm nop __endasm;
    __asm nop __endasm;
    __asm nop __endasm;
  }
}

void delay_ms(uint16_t ms) {
  while (ms--) {
    timer_delay_ticks(900u);
  }
}

static __xdata uint8_t line[16];

static void show(uint8_t row, const char *text) {
  uint8_t index = 0;

  while (index < 16u && text[index]) {
    line[index] = (uint8_t)text[index];
    ++index;
  }
  while (index < 16u) {
    line[index++] = (uint8_t)' ';
  }
  lcd_set_line(row);
  lcd_write_row(line);
}

void main(void) {
  lcd_init();
  show(0, "ST7920 12864 OK");
  show(1, "3-wire serial");
  show(2, "\xd6\xd0\xce\xc4\xb2\xe2\xca\xd4 OK"); /* GB2312 test */
  show(3, "CS high, 1 init");
  while (1) {
  }
}
