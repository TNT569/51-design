#include "lcd12864.h"

#include <stdint.h>

#include "common.h"
#include "timer.h"

/* ST7920 text DDRAM is not linear: line 3/4 start at 0x88/0x98, not 0xA0/0xB0
 * (those are graphics-RAM rows). Writing 16 bytes from each start address stays
 * inside the line. The simulator stub decodes these exact values, so a wrong
 * table makes the UI regression test fail instead of silently drawing nothing. */
static const __code uint8_t line_address[4] = {0x80u, 0x90u, 0x88u, 0x98u};

#ifdef WORD_TESTER_LCD_STUB

/* The 8052 simulator has no ST7920 attached. Rows are captured here so that
 * tools/check_sim_ui.py can dump them from the internal RAM and decode GB2312.
 * The rest of the firmware drives exactly the same lcd_* API. */
__idata uint8_t lcd_sim_screen[DISPLAY_ROWS][DISPLAY_COLS];
static uint8_t sim_row;
static uint8_t sim_column;
#define SIM_NO_LINE 0xffu

#else

/* One SCLK half period, roughly 4 machine cycles (~4.3 us at 11.0592 MHz). */
#define LCD_BIT_DELAY()                                                        \
  do {                                                                         \
    __asm nop __endasm;                                                        \
    __asm nop __endasm;                                                        \
    __asm nop __endasm;                                                        \
    __asm nop __endasm;                                                        \
  } while (0)

/* Datasheet serial sample (HS12864-15C, chapter 7.4): CS is raised for the
 * 24-bit frame and cleared again after every byte ("CLR CS" in WCOM/WCODE), so
 * CS idles low. The Proteus model also works with CS tied high, which is why
 * this used to be optional - on the real panel the pulse is required.
 * Build with -DLCD_CS_PULSE_PER_BYTE=0 to hold CS high instead. */
#ifndef LCD_CS_PULSE_PER_BYTE
#define LCD_CS_PULSE_PER_BYTE 1
#endif

static void serial_bit(uint8_t value) {
  LCD_SCLK = 0;
  LCD_SID = value;
  LCD_BIT_DELAY();
  LCD_SCLK = 1;
  LCD_BIT_DELAY();
}

/* ST7920 serial frame: 11111 | RW=0 | RS | 0 | D7..D4 | 0000 | D3..D0 | 0000.
 * There is no busy flag in serial mode, so every byte carries a fixed wait. */
static void send_byte(uint8_t is_data, uint8_t value) {
  uint8_t i;

#if LCD_CS_PULSE_PER_BYTE
  LCD_CS = 1;
#endif
  for (i = 0; i < 5u; ++i) {
    serial_bit(1);
  }
  serial_bit(0);
  serial_bit(is_data ? 1u : 0u);
  serial_bit(0);
  for (i = 0; i < 4u; ++i) {
    serial_bit((value >> (7u - i)) & 1u);
  }
  for (i = 0; i < 4u; ++i) {
    serial_bit(0);
  }
  for (i = 0; i < 4u; ++i) {
    serial_bit((value >> (3u - i)) & 1u);
  }
  for (i = 0; i < 4u; ++i) {
    serial_bit(0);
  }
#if LCD_CS_PULSE_PER_BYTE
  LCD_CS = 0;
#endif
  delay_us(LCD_CMD_WAIT_US);
}

#endif

void lcd_write_cmd(uint8_t command) {
#ifdef WORD_TESTER_LCD_STUB
  if (command == 0x01u) {
    uint8_t row;
    uint8_t column;

    for (row = 0; row < DISPLAY_ROWS; ++row) {
      for (column = 0; column < DISPLAY_COLS; ++column) {
        lcd_sim_screen[row][column] = ' ';
      }
    }
    sim_row = 0;
  } else if (command == 0x80u) {
    /* Hardcoded on purpose: the stub is the test oracle for line addressing and
     * must not follow the driver's own table. */
    sim_row = 0;
  } else if (command == 0x90u) {
    sim_row = 1;
  } else if (command == 0x88u) {
    sim_row = 2;
  } else if (command == 0x98u) {
    sim_row = 3;
  } else {
    /* Not a line address: like the controller, ignore the following writes. */
    sim_row = SIM_NO_LINE;
  }
  sim_column = 0;
#else
  send_byte(0, command);
#endif
}

void lcd_write_data(uint8_t value) {
#ifdef WORD_TESTER_LCD_STUB
  if (sim_row < DISPLAY_ROWS) {
    if (sim_column < DISPLAY_COLS) {
      lcd_sim_screen[sim_row][sim_column] = value;
    }
    ++sim_column;
  }
#else
  send_byte(1, value);
#endif
}

void lcd_set_line(uint8_t row) {
#ifdef WORD_TESTER_LCD_STUB
  lcd_write_cmd(line_address[row & 3u]);
#else
  lcd_write_cmd(line_address[row & 3u]);
#endif
}

void lcd_write_row(const uint8_t BUFFER_SPACE *bytes) {
  uint8_t column;

  for (column = 0; column < DISPLAY_COLS; ++column) {
    lcd_write_data(bytes[column]);
  }
}

void lcd_init(void) {
#ifdef WORD_TESTER_LCD_STUB
  lcd_write_cmd(0x01u);
#else
  /* Datasheet 5.5: power on, > 40 ms, then XRESET low -> high, > 100 us. The
   * board drives RST# from P3.5, so the pulse is ours to make. */
  LCD_CS = 1;
  LCD_SID = 1;
  LCD_SCLK = 1;
  delay_ms(LCD_POWER_ON_MS);
  LCD_RST = 0;
  delay_ms(LCD_RESET_LOW_MS);
  LCD_RST = 1;
  delay_ms(LCD_RESET_WAIT_MS);

  /* Function set, function set, display on, one single clear, entry mode. */
  lcd_write_cmd(0x30);
  delay_ms(LCD_INIT_WAIT_MS);
  lcd_write_cmd(0x30);
  delay_ms(LCD_INIT_WAIT_MS);
  lcd_write_cmd(0x0c);
  delay_ms(LCD_INIT_WAIT_MS);
  lcd_write_cmd(0x01);
  delay_ms(LCD_CLEAR_WAIT_MS);
  lcd_write_cmd(0x06);
#endif
}
