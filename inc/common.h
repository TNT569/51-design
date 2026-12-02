#ifndef COMMON_H
#define COMMON_H

#include "memspace.h"
#include "reg52.h"
#include "timing.h"

/* HS12864-15C / ST7920, three-wire synchronous serial interface.
 * Board wiring: pin 5 RS(CS) -> P3.2, pin 6 R/W(SID) -> P3.3,
 * pin 7 E(SCLK) -> P3.4, pin 17 RST# -> P3.5, PSB strapped to GND. */
#define LCD_CS P32
#define LCD_SID P33
#define LCD_SCLK P34
#define LCD_RST P35

/* Four keys on P1.0..P1.3, active low to GND (internal weak pull-ups).
 * Silkscreen KEY1..KEY4 runs top to bottom on P1.3..P1.0; mapping below is
 * "top = UP, then DOWN, OK, Cancel". key.c keeps its event tables in P1.0..P1.3
 * order, so change both places when swapping two keys. */
#define KEY_PORT P1
#define KEY_MASK 0x0fu
#define KEY_BIT_UP 3u
#define KEY_BIT_DOWN 2u
#define KEY_BIT_OK 1u
#define KEY_BIT_CANCEL 0u
#define KEY_COUNT 4u

/* STC89C5xRC auxiliary RAM select (SFR 0x8E): bit1 EXTRAM = 1 routes MOVX to an
 * external bus. Clearing it keeps MOVX inside the chip's 256-byte AUXRAM.
 * Parts without this SFR simply ignore the write. */
__sfr __at(0x8e) AUXR;

/* ST7920 text mode: 16 DDRAM bytes per row, 4 rows. */
#define DISPLAY_ROWS 4u
#define DISPLAY_COLS 16u

#endif
