/* Panel test: proves whether the controller accepts data at all.
 *
 * Follows the datasheet exactly:
 *   - power on, > 40 ms, XRESET low -> high, > 100 us
 *   - 30H  (> 100 us)  30H  (> 37 us)  0CH  (> 100 us)
 *   - 01H  (> 10 ms)   06H
 *   - every byte: CS high for the 24-bit frame, CS low afterwards (CLR CS),
 *     then 2 ms (as in the datasheet serial sample)
 *
 * Then it alternates between
 *   phase A: row 0 "TEST 1234" (ASCII) and rows 1..3 filled with the GB2312
 *            black square 0xA1F6 (8 per row),
 *   phase B: all rows blank,
 * so a working panel blinks visibly. UART (9600, P3.1) prints each phase, which
 * also proves the MCU is running if the panel stays blank.
 *
 * Build: make pantest   -> build/pantest.hex
 */

#include <stdint.h>

#include "common.h"

/* --------------------------------------------------------------- UART (TX) */

__sfr __at(0xc9) T2MOD;

static void uart_init(void) {
  SCON = 0x40;
  PCON &= 0x3f;
  T2CON = 0;
  T2MOD = 0;
  RCAP2H = 0xff;
  RCAP2L = 0xdc;
  TH2 = RCAP2H;
  TL2 = RCAP2L;
  RCLK = 0;
  TCLK = 1;
  TR2 = 1;
}

static void putc_(char value) {
  SBUF = value;
  while (!TI) {
  }
  TI = 0;
}

static void puts_(const char __code *text) {
  while (*text) {
    putc_(*text++);
  }
}

/* ------------------------------------------------------------- delays (nop) */

static void wait_cycles(uint8_t loops) {
  while (loops--) {
    __asm nop __endasm;
    __asm nop __endasm;
    __asm nop __endasm;
    __asm nop __endasm;
  }
}

/* ~1 ms per unit: 230 iterations of 4 nops at 11.0592 MHz / 12. */
static void wait_ms(uint16_t ms) {
  while (ms--) {
    wait_cycles(230u);
  }
}

/* ------------------------------------------------------------- LCD (serial) */

static void lcd_bit(uint8_t value) {
  LCD_SCLK = 0;
  LCD_SID = value;
  wait_cycles(4u);
  LCD_SCLK = 1;
  wait_cycles(4u);
}

static void lcd_byte(uint8_t is_data, uint8_t value) {
  uint8_t index;

  LCD_CS = 1;
  for (index = 0; index < 5u; ++index) {
    lcd_bit(1);
  }
  lcd_bit(0);
  lcd_bit(is_data ? 1u : 0u);
  lcd_bit(0);
  for (index = 0; index < 4u; ++index) {
    lcd_bit((value >> (7u - index)) & 1u);
  }
  for (index = 0; index < 4u; ++index) {
    lcd_bit(0);
  }
  for (index = 0; index < 4u; ++index) {
    lcd_bit((value >> (3u - index)) & 1u);
  }
  for (index = 0; index < 4u; ++index) {
    lcd_bit(0);
  }
  LCD_CS = 0;          /* CLR CS, as in the datasheet sample */
  wait_ms(LCD_BYTE_WAIT_MS); /* datasheet sample: 2 ms per byte */
}

static const __code uint8_t line_address[4] = {0x80u, 0x90u, 0x88u, 0x98u};

static void lcd_init(void) {
  wait_ms(LCD_POWER_ON_MS);
  LCD_RST = 0;
  wait_ms(LCD_RESET_LOW_MS);
  LCD_RST = 1;
  LCD_CS = 0;
  LCD_SID = 1;
  LCD_SCLK = 0;
  wait_ms(LCD_INIT_WAIT_MS);

  lcd_byte(0, 0x30);
  wait_ms(LCD_INIT_WAIT_MS);
  lcd_byte(0, 0x30);
  wait_ms(LCD_INIT_WAIT_MS);
  lcd_byte(0, 0x0c);
  wait_ms(LCD_INIT_WAIT_MS);
  lcd_byte(0, 0x01);
  wait_ms(LCD_CLEAR_WAIT_MS);
  lcd_byte(0, 0x06);
}

/* Write 16 bytes (8 full-width characters) starting at a line address. */
static void lcd_line(uint8_t row) {
  uint8_t index;

  lcd_byte(0, line_address[row & 3u]);
  for (index = 0; index < 16u; ++index) {
    lcd_byte(1, (uint8_t)0xa1u); /* lead of the black square */
    lcd_byte(1, (uint8_t)0xf6u); /* trail: GB2312 "■" */
  }
}

static void lcd_ascii(uint8_t row, const char __code *text) {
  uint8_t index;

  lcd_byte(0, line_address[row & 3u]);
  for (index = 0; index < 16u; ++index) {
    lcd_byte(1, text[index] ? (uint8_t)text[index] : (uint8_t)' ');
  }
}

static void lcd_blank(uint8_t row) {
  uint8_t column;

  lcd_byte(0, line_address[row & 3u]);
  for (column = 0; column < 16u; ++column) {
    lcd_byte(1, (uint8_t)' ');
  }
}

void main(void) {
  uint8_t row;

  uart_init();
  puts_("\r\npantest: init\r\n");
  lcd_init();

  while (1) {
    puts_("phase A: black squares\r\n");
    lcd_ascii(0, "TEST 1234       ");
    for (row = 1; row < 4u; ++row) {
      lcd_line(row);
    }
    wait_ms(TEST_PHASE_MS);

    puts_("phase B: blank\r\n");
    for (row = 0; row < 4u; ++row) {
      lcd_blank(row);
    }
    wait_ms(TEST_PHASE_MS);
  }
}
