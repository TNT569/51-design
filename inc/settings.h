#ifndef SETTINGS_H
#define SETTINGS_H

#include <stdbool.h>
#include <stdint.h>

/* Next session state. It shares the 16-byte state record with the error bitmap,
 * so a single append persists both (one EEPROM write per user action). */
typedef struct {
  uint8_t menu_mode; /* high nibble: menu item, low nibble: study mode */
  uint8_t word_index;
  uint8_t correct;
  uint8_t page;
} Settings;

#define SETTINGS_MENU_MASK 0xf0u
#define SETTINGS_MODE_MASK 0x0fu
#define SETTINGS_ENTRY(menu, mode) ((uint8_t)(((menu) << 4) | ((mode) & 0x0fu)))

#define SETTINGS_MENU(settings) ((uint8_t)((settings).menu_mode >> 4))
#define SETTINGS_MODE(settings) ((uint8_t)((settings).menu_mode & 0x0fu))

void settings_load(Settings *settings);
bool settings_save(const Settings *settings);

#endif
