/* Bring-up probe: UART diagnostics + LCD interface variant sweep.
 *
 * UART: 9600 8N1, MCU TXD = P3.1 -> adapter RX, MCU RXD = P3.0 <- adapter TX,
 *       common ground. Nothing else is required; the image uses no MOVX RAM, no
 *       EEPROM and no interrupts, so it runs on AT89C52 and STC alike.
 *
 * Every ~2 s the image re-initialises the panel with another interface variant
 * (CS idle level / CS pulse / SCLK speed) and writes the variant name on row 0.
 * Watch the panel: as soon as one variant shows text, the banner tells us which
 * one. The same information is printed on the UART.
 *
 * Build: make uarttest   -> build/uarttest.hex
 */

#include <stdint.h>

#include "common.h"

/* --------------------------------------------------------------- UART (TX) */

__sfr __at(0xc9) T2MOD;

static void uart_init(void) {
  SCON = 0x40;   /* mode 1, receiver off: TX only */
  PCON &= 0x3f;
  T2CON = 0;
  T2MOD = 0;
  RCAP2H = 0xff; /* 11.0592 MHz / (32 * 36) = 9600 */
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

static void put_hex(uint8_t value) {
  putc_("0123456789ABCDEF"[value >> 4]);
  putc_("0123456789ABCDEF"[value & 0x0fu]);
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

/* ------------------------------------------------------------- LCD probe --- */

/* cs_mode 0: CS idles high, never touched after init (demo behaviour)
 * cs_mode 1: CS idles high, pulsed low after every byte
 * cs_mode 2: CS idles low,  pulsed high after every byte (active-low select) */
static uint8_t cs_mode;
static uint8_t bit_nops;
static uint8_t bit_invert;
static uint8_t reset_pulse; /* 1: RST# low pulse first, 0: only hold high */
static uint8_t noise_only;  /* 1: stop after display-on, keep DDRAM untouched */ /* 0: idle low, latch on rising edge (ST7920 nominal)
                            * 1: idle high, changed while high, latch on falling */

static void lcd_bit(uint8_t value) {
  if (!bit_invert) {
    LCD_SCLK = 0;
    LCD_SID = value;
    wait_cycles(bit_nops);
    LCD_SCLK = 1;
    wait_cycles(bit_nops);
  } else {
    LCD_SCLK = 1;
    LCD_SID = value;
    wait_cycles(bit_nops);
    LCD_SCLK = 0;
    wait_cycles(bit_nops);
  }
}

static void lcd_byte(uint8_t is_data, uint8_t value) {
  uint8_t index;

  if (cs_mode != 2u) {
    LCD_CS = 1;
  } else {
    LCD_CS = 0;
  }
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
  if (cs_mode == 1u) {
    LCD_CS = 0;   /* latch pulse, as the datasheet sample does (CLR CS) */
  } else if (cs_mode == 2u) {
    LCD_CS = 1;   /* latch pulse for active-low modules */
  }
  /* Datasheet sample waits 2 ms after every byte; instruction time is 72 us
   * (1.6 ms for clear) so 2 ms can never be too short. */
  wait_ms(LCD_BYTE_WAIT_MS);
}

static const __code uint8_t line_address[4] = {0x80u, 0x90u, 0x88u, 0x98u};

/* Generic pointer: accepts both code literals and the runtime label. */
static void lcd_show(const char *text, uint8_t row) {
  uint8_t index;

  lcd_byte(0, line_address[row & 3u]);
  for (index = 0; index < 16u; ++index) {
    lcd_byte(1, text[index] ? (uint8_t)text[index] : (uint8_t)' ');
  }
}

static void lcd_variant(uint8_t mode, uint8_t nops, uint8_t invert,
                        uint8_t pulse, uint8_t noise_only) {
  cs_mode = mode;
  bit_nops = nops;
  bit_invert = invert;
  reset_pulse = pulse;

  /* Datasheet 5.5: power on, > 40 ms, then XRESET low -> high, > 100 us. */
  wait_ms(LCD_POWER_ON_MS);
  if (pulse) {
    LCD_RST = 0;
    wait_ms(LCD_RESET_LOW_MS);
  }
  LCD_RST = 1;
  LCD_CS = (mode == 2u) ? 0 : 1;
  LCD_SID = 1;
  LCD_SCLK = invert ? 1 : 0;
  wait_ms(LCD_INIT_WAIT_MS);

  lcd_byte(0, 0x30);       /* function set   */
  wait_ms(LCD_INIT_WAIT_MS);              /* > 100 us       */
  lcd_byte(0, 0x30);       /* function set   */
  wait_ms(LCD_INIT_WAIT_MS);              /* > 37 us        */
  lcd_byte(0, 0x0c);       /* display on     */
  if (noise_only) {
    return;                /* keep DDRAM: noise proves the data path */
  }
  wait_ms(LCD_INIT_WAIT_MS);              /* > 100 us       */
  lcd_byte(0, 0x01);       /* clear display  */
  wait_ms(LCD_CLEAR_WAIT_MS);             /* > 10 ms        */
  lcd_byte(0, 0x06);       /* entry mode     */
}

/* Drive the four LCD lines high, read them back, then drive them low and read
 * back. Expect 0x3C / 0x00 on (P3 & 0x3C): a differing value means the line is
 * loaded or shorted somewhere between the MCU and the module. */
static void pin_test(void) {
  uint8_t high;
  uint8_t low;

  LCD_CS = 1;
  LCD_SID = 1;
  LCD_SCLK = 1;
  LCD_RST = 1;
  wait_ms(LCD_INIT_WAIT_MS);
  high = (uint8_t)(P3 & 0x3cu);

  LCD_CS = 0;
  LCD_SID = 0;
  LCD_SCLK = 0;
  LCD_RST = 0;
  wait_ms(LCD_INIT_WAIT_MS);
  low = (uint8_t)(P3 & 0x3cu);

  LCD_CS = 1;
  LCD_SID = 1;
  LCD_SCLK = 1;
  LCD_RST = 1;

  puts_("pin_test high=0x");
  put_hex(high);
  puts_(" low=0x");
  put_hex(low);
  puts_(" (want 3C/00)\r\n");
}

static const __code char msg_hello[] = "ST7920 12864 OK ";
static const __code char msg_font[] = "\xd6\xd0\xce\xc4\xb2\xe2\xca\xd4 OK     ";
static const __code char msg_uart[] = "9600 8N1 debug  ";

static void report_variant(uint8_t index, uint8_t mode, uint8_t nops,
                          uint8_t invert, uint8_t pulse) {
  char name[16];
  uint8_t i;

  for (i = 0; i < 16u; ++i) {
    name[i] = ' ';
  }
  name[0] = 'P';
  name[1] = 'R';
  name[2] = 'O';
  name[3] = 'B';
  name[4] = 'E';
  name[5] = ' ';
  name[6] = (char)('A' + index);
  name[8] = 'c';
  name[9] = 's';
  name[10] = (char)('0' + mode);
  name[12] = 'p';
  name[13] = (char)('0' + invert);
  name[14] = 'r';
  name[15] = (char)('0' + reset_pulse);

  lcd_show(name, 0);
  lcd_show(msg_hello, 1);
  lcd_show(msg_font, 2);
  lcd_show(msg_uart, 3);

  puts_("variant ");
  putc_((char)('A' + index));
  puts_(" cs=");
  putc_((char)('0' + mode));
  puts_(" nops=");
  put_hex(nops);
  puts_(" invert=");
  putc_((char)('0' + invert));
  puts_(" reset=");
  putc_((char)('0' + pulse));
  if (noise_only) {
    puts_(" noise");
  }
  puts_("\r\n");
}

void main(void) {
  /* A: datasheet sample (CS pulse per byte, fast SCLK)
   * B: CS held high (demo behaviour)      F: A without clear (DDRAM noise)
   * C: CS active low                      G: A with very slow SCLK
   * D: A with slow SCLK                   H: A without RST pulse
   * E: A with inverted SCLK sampling */
  static const __code uint8_t modes[8] = {1, 0, 2, 1, 1, 1, 1, 1};
  static const __code uint8_t speeds[8] = {4, 4, 4, 20, 4, 4, 60, 4};
  static const __code uint8_t inverts[8] = {0, 0, 0, 0, 1, 0, 0, 0};
  static const __code uint8_t resets[8] = {1, 1, 1, 1, 1, 1, 1, 0};
  static const __code uint8_t noise[8] = {0, 0, 0, 0, 0, 1, 0, 0};
  uint8_t index;
  uint8_t p3_read;

  uart_init();
  puts_("\r\n\r\nHS12864-15C probe\r\n");
  pin_test();

  /* Pin sanity: drive the LCD lines high and read the port back. A line that
   * reads 0 while driven high is shorted or loaded (RST# divider, wiring). */
  LCD_RST = 1;
  LCD_CS = 1;
  LCD_SID = 1;
  LCD_SCLK = 1;
  wait_ms(LCD_INIT_WAIT_MS);
  p3_read = P3;
  puts_("P3 driven high, read 0x");
  put_hex(p3_read);
  puts_(" (expect bits 2-5 set)\r\n");
  puts_("P1 keys now 0x");
  put_hex((uint8_t)(P1 & 0x0fu));
  puts_("\r\n");

  index = 0;
  while (1) {
    /* Start from variant A again after the sweep, so a working variant shows up
     * again instead of being replaced by a failing one forever. */
    if (index >= 8u) {
      index = 0;
    }
    pin_test();
    lcd_variant(modes[index], speeds[index], inverts[index], resets[index],
                noise[index]);
    report_variant(index, modes[index], speeds[index], inverts[index],
                   resets[index]);

    /* 2 s of key polling, printed inline so the serial log doubles as a key
     * tester. */
    {
      uint8_t tick;
      uint8_t last = 0x0fu;

      for (tick = 0; tick < 6u; ++tick) {
        uint8_t keys = (uint8_t)(P1 & 0x0fu);
        if (keys != last) {
          last = keys;
          puts_("P1=0x");
          put_hex((uint8_t)(0xf0u | keys));
          puts_("\r\n");
        }
        wait_ms(TEST_KEY_POLL_MS);
      }
    }
    ++index;
  }
}
