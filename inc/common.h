#ifndef COMMON_H
#define COMMON_H

#include "memspace.h"
#include "reg52.h"

/* ST7920 12864 text LCD, three-wire synchronous serial interface.
 * PSB must be strapped low so the module selects serial mode. */
#define LCD_CS P20
#define LCD_SID P21
#define LCD_SCLK P22

/* Four keys on P1.0..P1.3, active low (internal weak pull-ups).
 * The physical order is defined here only; key.c maps bit index to event. */
#define KEY_PORT P1
#define KEY_MASK 0x0fu
#define KEY_BIT_UP 0u
#define KEY_BIT_DOWN 1u
#define KEY_BIT_OK 2u
#define KEY_BIT_CANCEL 3u
#define KEY_COUNT 4u

/* STC89C5xRC auxiliary RAM select (SFR 0x8E): bit1 EXTRAM = 1 routes MOVX to an
 * external bus. Clearing it keeps MOVX inside the chip's 256-byte AUXRAM.
 * Parts without this SFR simply ignore the write. */
__sfr __at(0x8e) AUXR;

/* ST7920 text mode: 16 DDRAM bytes per row, 4 rows. */
#define DISPLAY_ROWS 4u
#define DISPLAY_COLS 16u

#endif
