#include <stdbool.h>
#include <stdint.h>

#include "common.h"
#include "display.h"
#include "error_log.h"
#include "key.h"
#include "lcd12864.h"
#include "memspace.h"
#include "timer.h"
#include "ui_text.h"
#include "vocab.h"

#ifndef WORD_TESTER_SIMULATOR
#include "serial_vocab.h"
#include "uart.h"
#endif

typedef enum {
  SCREEN_MENU,
  SCREEN_WORD,
  SCREEN_IMPORT,
  SCREEN_SUMMARY
} Screen;

#define MENU_ITEMS 4u

#ifdef WORD_TESTER_FAST_TIMING
/* Only the s51 row-dump image uses short prompts, so the script runs quickly.
 * The Proteus/AT89C52 image shows the real 1.0/1.5 s prompts. */
#define FEEDBACK_TICKS 3u
#define MESSAGE_TICKS 10u
#define INPUT_LOCK_TICKS 1u
#else
/* 300 ms was unreadable on the real panel; the prompt now stays for a second
 * and a half on information screens. */
#define FEEDBACK_TICKS 100u  /* 1.0 s: known / missed / removed / kept */
#define MESSAGE_TICKS 150u   /* 1.5 s: cleared / empty / save fail / aborted */
#define INPUT_LOCK_TICKS 15u /* 150 ms: swallow a duplicate press after judging */
#endif

static __idata Screen screen;
static __idata bool list_errors;
static __idata bool revealed;
static __idata uint8_t position;
static __idata uint8_t menu;
static __idata uint8_t list_total;
static __idata uint8_t row_length;

static __idata bool overlay_active;
static __idata uint16_t overlay_deadline;
static __idata uint16_t input_lock_until;

static BUFFER_SPACE char row_text[DISPLAY_COLS + 1u];

#ifndef WORD_TESTER_SIMULATOR
static __idata uint8_t last_import_state;
static __idata uint8_t last_import_received;
#endif

/* ---------------------------------------------------------------- row build */

static void row_begin(void) {
  row_length = 0;
  row_text[0] = '\0';
}

static void row_add_digit(uint8_t value) {
  if (row_length < DISPLAY_COLS) {
    row_text[row_length++] = (char)('0' + (value % 10u));
    row_text[row_length] = '\0';
  }
}

static void row_add(const char *text) {
  while (*text && row_length < DISPLAY_COLS) {
    row_text[row_length++] = *text++;
  }
  row_text[row_length] = '\0';
}

static void row_add_number(uint8_t value, uint8_t digits) {
  if (digits >= 3u) {
    uint8_t hundreds = 0;
    while (value >= 100u) {
      value = (uint8_t)(value - 100u);
      ++hundreds;
    }
    row_add_digit(hundreds);
  }
  if (digits >= 2u) {
    uint8_t tens = 0;
    while (value >= 10u) {
      value = (uint8_t)(value - 10u);
      ++tens;
    }
    row_add_digit(tens);
  }
  row_add_digit(value);
}

static void row_show(uint8_t line) {
  display_row_bytes(line, (const uint8_t BUFFER_SPACE *)row_text, row_length);
}

static void meaning_row(void) {
  uint8_t index = 0;

  while (index < DISPLAY_COLS && vocab_word.meaning[index]) {
    ++index;
  }
  display_row_bytes(2, (const uint8_t BUFFER_SPACE *)vocab_word.meaning, index);
}

/* ------------------------------------------------------------------- screens */

static void draw_menu(void) {
  uint8_t item;

  for (item = 0; item < MENU_ITEMS; ++item) {
    row_begin();
    row_add(menu == item ? ">" : " ");
    if (item == 0u) {
      row_add(UI_MENU_1);
    } else if (item == 1u) {
      row_add(UI_MENU_2);
      row_add_number(errors_count(), 2u);
      row_add(UI_CLOSE_PAREN);
    } else if (item == 2u) {
      row_add(UI_MENU_3);
    } else {
      row_add(UI_MENU_4);
    }
    row_show(item);
  }
}

static bool load_current(void) {
  if (list_errors) {
    list_total = errors_count();
    return errors_read(position, &vocab_word);
  }
  list_total = quiz_total();
  return quiz_read(position, &vocab_word);
}

static void draw_word(void) {
  if (!load_current()) {
    screen = SCREEN_MENU;
    draw_menu();
    return;
  }
  row_begin();
  row_add("[");
  if (list_errors) {
    row_add(UI_TAG_ERROR);
    row_add_number((uint8_t)(position + 1u), 2u);
    row_add("/");
    row_add_number(list_total, 2u);
  } else {
    row_add_number((uint8_t)(position + 1u), 3u);
    row_add("/");
    row_add_number(list_total, 3u);
  }
  row_add("]");
  if (revealed) {
    row_add(" ");
    row_add((const char *)vocab_word.part);
  } else if (!list_errors) {
    row_add(UI_TAG_DAILY);
  }
  row_show(0);

  row_begin();
  row_add((const char *)vocab_word.spelling);
  row_show(1);

  if (!revealed) {
    row_begin();
    row_add((const char *)vocab_word.part);
    row_show(2);
    row_begin();
    row_add(UI_HINT_MEANING);
    row_show(3);
  } else {
    meaning_row();
    row_begin();
    row_add(list_errors ? UI_HINT_ERRBOOK : UI_HINT_JUDGE);
    row_show(3);
  }
}

static void draw_summary(void) {
  uint8_t accurate;

  row_begin();
  row_add(UI_RESULT_ANSWERED);
  row_add_number(quiz_answered(), 2u);
  row_add(" ");
  row_add(UI_RESULT_KNOWN);
  row_add_number(quiz_known(), 2u);
  row_show(0);

  accurate = quiz_accuracy();
  row_begin();
  row_add(UI_RESULT_RATE);
  if (accurate >= 100u) {
    row_add("100");
  } else {
    row_add_number(accurate, 2u);
  }
  row_add("%");
  row_show(1);

  row_begin();
  row_show(2);

  row_begin();
  row_add(UI_HINT_RESULT);
  row_show(3);
}

#ifndef WORD_TESTER_SIMULATOR
static void draw_import(void) {
  const char __code *status = UI_IMPORT_WAIT;

  switch ((ImportState)last_import_state) {
  case IMPORT_RECEIVING:
    status = UI_IMPORT_RECV;
    break;
  case IMPORT_DONE:
    status = UI_IMPORT_DONE;
    break;
  case IMPORT_FAILED:
    status = UI_IMPORT_FAIL;
    break;
  default:
    break;
  }
  row_begin();
  row_add(UI_IMPORT_TITLE);
  row_show(0);
  row_begin();
  row_add(status);
  row_show(1);
  row_begin();
  row_add(UI_IMPORT_COUNT);
  row_add_number(last_import_received, 3u);
  row_add("/");
  row_add_number(serial_vocab_total(), 3u);
  row_show(2);
  row_begin();
  row_add(UI_IMPORT_HINT);
  row_show(3);
}
#endif

static void draw_screen(void) {
  switch (screen) {
  case SCREEN_MENU:
    draw_menu();
    break;
  case SCREEN_WORD:
    draw_word();
    break;
  case SCREEN_SUMMARY:
    draw_summary();
    break;
#ifndef WORD_TESTER_SIMULATOR
  case SCREEN_IMPORT:
    draw_import();
    break;
#endif
  default:
    break;
  }
}

static void show_overlay(const char __code *text, uint16_t ticks) {
  /* Draw the underlying screen first, then put the prompt on row 3 only: the
   * word above stays visible and only one row is rewritten. */
  draw_screen();
  row_begin();
  row_add(text);
  row_show(3);
  overlay_active = true;
  overlay_deadline = (uint16_t)(timer_ticks() + ticks);
  input_lock_until = (uint16_t)(timer_ticks() + INPUT_LOCK_TICKS);
}

/* --------------------------------------------------------------------- flow */

static void start_round(bool errors_only) {
  list_errors = errors_only;
  if (errors_only) {
    if (!errors_start()) {
      show_overlay(UI_MSG_EMPTY, MESSAGE_TICKS);
      return;
    }
  } else if (!quiz_start(false)) {
    show_overlay(UI_MSG_EMPTY, MESSAGE_TICKS);
    return;
  }
  position = 0;
  revealed = false;
  screen = SCREEN_WORD;
  draw_screen();
}

static void move_word(int8_t step) {
  uint8_t count = list_errors ? errors_count() : quiz_total();

  if (count == 0u) {
    return;
  }
  if (step < 0) {
    position = (uint8_t)(position == 0u ? count - 1u : position - 1u);
  } else {
    ++position;
    if (position >= count) {
      position = 0;
    }
  }
  draw_screen();
}

static void judge(bool known) {
  uint8_t next;

  if (!quiz_answer_at(position, known)) {
    show_overlay(UI_MSG_SAVE_FAIL, MESSAGE_TICKS);
    return;
  }
  next = quiz_next_position();
  if (next >= quiz_total()) {
    screen = SCREEN_SUMMARY;
    draw_screen();
    return;
  }
  position = next;
  revealed = false;
  show_overlay(known ? UI_MSG_KNOWN : UI_MSG_MISSED, FEEDBACK_TICKS);
}

static void error_judge(bool remove) {
  if (remove) {
    if (!errors_remove(position)) {
      show_overlay(UI_MSG_SAVE_FAIL, MESSAGE_TICKS);
      return;
    }
    if (errors_count() == 0u) {
      screen = SCREEN_MENU;
      show_overlay(UI_MSG_CLEARED, MESSAGE_TICKS);
      return;
    }
    if (position >= errors_count()) {
      position = 0;
    }
    revealed = false;
    show_overlay(UI_MSG_REMOVED, FEEDBACK_TICKS);
    return;
  }
  if (errors_count() == 0u) {
    screen = SCREEN_MENU;
    show_overlay(UI_MSG_EMPTY, MESSAGE_TICKS);
    return;
  }
  ++position;
  if (position >= errors_count()) {
    position = 0;
  }
  revealed = false;
  show_overlay(UI_MSG_KEPT, FEEDBACK_TICKS);
}

static void clear_error_book(void) {
  if (!errors_clear()) {
    show_overlay(UI_MSG_SAVE_FAIL, MESSAGE_TICKS);
    return;
  }
  show_overlay(UI_MSG_CLEARED, MESSAGE_TICKS);
}

#ifndef WORD_TESTER_SIMULATOR
static void start_import(void) {
  serial_vocab_cancel();
  last_import_state = (uint8_t)serial_vocab_state();
  last_import_received = serial_vocab_received();
  screen = SCREEN_IMPORT;
  draw_screen();
}

static void poll_import(void) {
  uint8_t state;
  uint8_t received;

  serial_vocab_poll();
  state = (uint8_t)serial_vocab_state();
  received = serial_vocab_received();
  if (state != last_import_state || received != last_import_received) {
    last_import_state = state;
    last_import_received = received;
    draw_import();
  }
}
#endif

/* --------------------------------------------------------------- key router */

static void handle_key(KeyEvent event) {
  if (event == KEY_NONE) {
    return;
  }
  /* A press right after judging must not grade the next word by accident, but a
   * deliberate press dismisses the prompt instead of waiting for it. */
  if ((int16_t)(timer_ticks() - input_lock_until) < 0) {
    return;
  }
  overlay_active = false;

  switch (screen) {
  case SCREEN_MENU:
    if (event == KEY_UP || event == KEY_DOWN) {
      menu = (uint8_t)(event == KEY_UP ? (menu + MENU_ITEMS - 1u) % MENU_ITEMS
                                       : (menu + 1u) % MENU_ITEMS);
      draw_menu();
    } else if (event == KEY_OK || event == KEY_OK_LONG) {
      if (menu == 0u) {
        start_round(false);
      } else if (menu == 1u) {
        start_round(true);
      } else if (menu == 2u) {
#ifndef WORD_TESTER_SIMULATOR
        start_import();
#else
        show_overlay(UI_MSG_IMPORT_ERR, MESSAGE_TICKS);
#endif
      } else {
        clear_error_book();
      }
    }
    break;
  case SCREEN_WORD:
    if (!revealed) {
      if (event == KEY_OK || event == KEY_OK_LONG) {
        revealed = true;
        draw_screen();
      } else if (event == KEY_CANCEL || event == KEY_CANCEL_LONG) {
        screen = SCREEN_MENU;
        draw_screen();
      } else if (event == KEY_UP || event == KEY_DOWN) {
        move_word(event == KEY_UP ? -1 : 1);
      }
    } else if (event == KEY_OK) {
      /* X: "I do not know it" / keep it in the error book. */
      if (list_errors) {
        error_judge(false);
      } else {
        judge(false);
      }
    } else if (event == KEY_CANCEL) {
      /* V: mastered / remove it from the error book. */
      if (list_errors) {
        error_judge(true);
      } else {
        judge(true);
      }
    } else if (event == KEY_CANCEL_LONG) {
      screen = SCREEN_MENU;
      draw_screen();
    }
    break;
  case SCREEN_SUMMARY:
    if (event == KEY_OK || event == KEY_OK_LONG) {
      quiz_restart();
      position = 0;
      revealed = false;
      screen = SCREEN_WORD;
      draw_screen();
    } else if (event == KEY_CANCEL || event == KEY_CANCEL_LONG) {
      screen = SCREEN_MENU;
      draw_screen();
    }
    break;
#ifndef WORD_TESTER_SIMULATOR
  case SCREEN_IMPORT:
    if (event == KEY_CANCEL) {
      serial_vocab_cancel();
      screen = SCREEN_MENU;
      show_overlay(UI_MSG_ABORTED, MESSAGE_TICKS);
    }
    break;
#endif
  default:
    break;
  }
}

void main(void) {
  KeyEvent event;

  /* Every row buffer lives in XRAM; make sure MOVX hits the chip's internal
   * AUXRAM and not an absent external bus. */
  AUXR &= (uint8_t)~0x02u;

  key_init();
  timer_init();
  lcd_init();
  display_invalidate();
  /* Visible proof that the panel and the driver work, printed before anything
   * that touches the EEPROM: if this line never appears, the fault is in the
   * wiring/driver or in the flashed image, not in the storage layer. */
  row_begin();
  row_add("ST7920 12864 OK");
  row_show(0);

  error_log_init();
  vocab_init();
  screen = SCREEN_MENU;
  menu = 0;
  draw_screen();
#ifndef WORD_TESTER_SIMULATOR
  uart_init();
  serial_vocab_init();
#endif

  while (1) {
    event = key_next();
    if (event != KEY_NONE) {
      handle_key(event);
    }
#ifndef WORD_TESTER_SIMULATOR
    if (screen == SCREEN_IMPORT) {
      poll_import();
    }
#endif
    if (overlay_active && (int16_t)(timer_ticks() - overlay_deadline) >= 0) {
      overlay_active = false;
      draw_screen();
    }
  }
}
