/* Bring-up image: real ST7920 driver + raw key readout, nothing else.
 *
 * Flash build/lcdtest.hex and look at the panel:
 *   row 0  "ST7920 12864 OK"   driver + RST + wiring alive
 *   row 1  "K1=UP K2=DOWN"     current key mapping in firmware
 *   row 2  "中文测试 OK"        GB2312 font (module must have the Chinese ROM)
 *   row 3  "P1=0xFF --"        live P1 value and the key that is pressed
 *
 * Press each key one at a time and note the hex value; that tells us exactly
 * which P1 bit the silkscreen key is on.
 *
 * Build: make lcdtest
 */

#include <stdint.h>

#include "lcd12864.h"
#include "reg52.h"
#include "timing.h"

void timer_delay_ticks(uint16_t ticks);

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

static const __code char row_driver[] = "ST7920 12864 OK ";
static const __code char row_map[] = "K1=UP K2=DOWN   ";
static const __code char row_font[] = "\xd6\xd0\xce\xc4\xb2\xe2\xca\xd4 OK     ";

/* Built with -DWORD_TESTER_NO_XRAM, so this lands in idata and the same
 * image runs on an AT89C52 (no MOVX RAM) and on the STC part. */
static BUFFER_SPACE uint8_t screen_row[16];
static __idata uint8_t last_p1 = 0xffu;

static void show(const char __code *text, uint8_t row) {
  uint8_t index;

  for (index = 0; index < 16u; ++index) {
    screen_row[index] = (uint8_t)text[index];
  }
  lcd_set_line(row);
  lcd_write_row(screen_row);
}

static uint8_t hex_digit(uint8_t value) {
  value &= 0x0fu;
  return (uint8_t)(value < 10u ? ('0' + value) : ('A' + value - 10u));
}

static void show_p1(uint8_t value) {
  uint8_t index;

  screen_row[0] = 'P';
  screen_row[1] = '1';
  screen_row[2] = '=';
  screen_row[3] = '0';
  screen_row[4] = 'x';
  screen_row[5] = hex_digit(value >> 4);
  screen_row[6] = hex_digit(value);
  screen_row[7] = ' ';
  if (value == 0xffu) {
    screen_row[8] = '-';
    screen_row[9] = '-';
    screen_row[10] = ' ';
  } else if (!(value & 0x01u)) {
    screen_row[8] = 'K';
    screen_row[9] = '4';          /* P1.0 */
    screen_row[10] = ' ';
  } else if (!(value & 0x02u)) {
    screen_row[8] = 'K';
    screen_row[9] = '3';          /* P1.1 */
    screen_row[10] = ' ';
  } else if (!(value & 0x04u)) {
    screen_row[8] = 'K';
    screen_row[9] = '2';          /* P1.2 */
    screen_row[10] = ' ';
  } else if (!(value & 0x08u)) {
    screen_row[8] = 'K';
    screen_row[9] = '1';          /* P1.3 */
    screen_row[10] = ' ';
  }
  for (index = 11; index < 16u; ++index) {
    screen_row[index] = ' ';
  }
  lcd_set_line(3);
  lcd_write_row(screen_row);
}

void main(void) {
  uint8_t sample;

  lcd_init();
  show(row_driver, 0);
  show(row_map, 1);
  show(row_font, 2);
  show_p1(0xffu);

  while (1) {
    sample = P1 & 0x0fu;
    if (sample != (last_p1 & 0x0fu)) {
      delay_ms(KEY_DEBOUNCE_MS);
      sample = P1 & 0x0fu;
      if (sample != (last_p1 & 0x0fu)) {
        last_p1 = (uint8_t)(0xf0u | sample);
        /* Keep the four low bits, show the full port value for clarity. */
        show_p1((uint8_t)(0xf0u | sample));
      }
    }
  }
}
