#ifndef LCD12864_H
#define LCD12864_H

#include <stdint.h>

#include "memspace.h"

void lcd_init(void);
void lcd_write_cmd(uint8_t command);
void lcd_write_data(uint8_t value);
void lcd_set_line(uint8_t row);
void lcd_write_row(const uint8_t BUFFER_SPACE *bytes);

#endif
