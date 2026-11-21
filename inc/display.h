#ifndef DISPLAY_H
#define DISPLAY_H

#include <stdint.h>

/* Row cache + changed-row-only refresh for the ST7920 text display.
 * Callers hand over already width-checked GB2312 bytes (<= 16); the layer pads
 * with spaces and only rewrites rows whose 16 DDRAM bytes actually changed. */

void display_invalidate(void);
void display_row_bytes(uint8_t row, const uint8_t __xdata *bytes, uint8_t length);

#endif
