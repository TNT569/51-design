/* Panel smoke test + XRAM self test, real ST7920 driver only.
 *
 * Build:  make lcdtest      -> build/lcdtest.hex
 * Flash it and look at the four rows:
 *   row 0..2  are copied straight from code memory (they do not touch XRAM),
 *             so they must appear even if the extended RAM is broken;
 *   row 3     is "XRAM OK" or "XRAM BAD!".
 *
 *   all four rows + XRAM OK   -> driver and XRAM are fine; the fault is later
 *                               in the boot path (storage) or the wrong hex
 *   rows 0..2 but XRAM BAD!   -> the chip's auxiliary RAM is not usable, which
 *                               explains a completely blank screen in the full
 *                               firmware (all row buffers live in XRAM)
 *   nothing at all            -> wiring / PSB / contrast / CS polarity; retry
 *                               with -DLCD_CS_PULSE_PER_BYTE=1
 */

#include <stdint.h>

#include "lcd12864.h"

/* STC89C5xRC auxiliary RAM select: bit1 EXTRAM. Clearing it forces MOVX to the
 * internal 256-byte AUXRAM instead of an (absent) external bus. Harmless on
 * parts without this SFR. */
__sfr __at(0x8e) AUXR;

/* Loop-based delays: accuracy does not matter, only that SCLK is slow enough.
 * (timer.h is deliberately not included: its interrupt prototype would pull the
 * Timer0 vector into this tiny image.) */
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

/* Exactly 16 visible bytes plus the terminator, so lcd_write_row writes no NUL. */
static const __code char msg0[] = "ST7920 12864 OK ";
static const __code char msg1[] = "3-wire serial   ";
static const __code char msg2[] = "\xd6\xd0\xce\xc4\xb2\xe2\xca\xd4 OK     ";
static const __code char msg_ok[] = "XRAM OK         ";
static const __code char msg_bad[] = "XRAM BAD!       ";

static volatile __xdata uint8_t probe[4];

static void put(const char __code *text, uint8_t row) {
  uint8_t index;
  uint8_t buffer[16];

  for (index = 0; index < 16u; ++index) {
    buffer[index] = (uint8_t)text[index];
  }
  lcd_set_line(row);
  lcd_write_row(buffer);
}

void main(void) {
  /* Must run before anything touches a __xdata buffer. */
  AUXR &= (uint8_t)~0x02u;

  probe[0] = 0x5a;
  probe[1] = 0xa5;
  probe[2] = 0x33;
  probe[3] = 0x00;

  lcd_init();
  put(msg0, 0);
  put(msg1, 1);
  put(msg2, 2);
  put((probe[0] == 0x5a && probe[1] == 0xa5 && probe[2] == 0x33
       && probe[3] == 0x00) ? msg_ok : msg_bad, 3);

  while (1) {
  }
}
