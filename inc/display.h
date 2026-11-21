#ifndef DISPLAY_H
#define DISPLAY_H

#include <stdint.h>

#include "memspace.h"

/* Row refresh for the ST7920. Callers pass already width-checked GB2312 bytes
 * (<= 16); the layer pads with spaces. On STC parts a 4x16 shadow makes it
 * rewrite only changed rows; with WORD_TESTER_NO_XRAM the shadow is dropped
 * (AT89C52 has no MOVX RAM) and every row is rewritten. */

void display_invalidate(void);
void display_row_bytes(uint8_t row, const uint8_t BUFFER_SPACE *bytes,
                       uint8_t length);

#endif
