#include <stdbool.h>
#include <stdint.h>

#include "common.h"
#include "display.h"
#include "error_log.h"
#include "key.h"
#include "lcd12864.h"
#include "settings.h"
#include "timer.h"
#include "ui_text.h"
#include "vocab.h"

#ifndef WORD_TESTER_SIMULATOR
#include "serial_vocab.h"
#include "uart.h"
#endif

typedef enum {
  SCREEN_MENU,
  SCREEN_STUDY_A,
  SCREEN_STUDY_B,
  SCREEN_ERR_A,
  SCREEN_ERR_B,
  SCREEN_RESULT,
  SCREEN_IMPORT,
  SCREEN_MESSAGE
} Screen;

#define MENU_ITEMS 4u
#define MODE_DAILY 0u
#define MODE_ERRORS 1u

#ifdef WORD_TESTER_SIMULATOR
#define FEEDBACK_TICKS 3u
#define MESSAGE_TICKS 10u
#else
#define FEEDBACK_TICKS 30u  /* 300 ms judge prompt */
#define MESSAGE_TICKS 100u  /* 1 s information prompt */
#endif
#define SETTINGS_DELAY 20u  /* at most one state write per 200 ms */

static __idata Screen screen;
static __idata Screen message_next;
static const char __code *message_text;
static __idata uint16_t message_deadline;

static __idata Settings settings;
static __idata bool settings_dirty;
static __idata uint16_t settings_deadline;

static __idata bool list_errors;
static __idata uint8_t position;
static __idata uint8_t page;
static __idata uint8_t page_count;
static __idata uint8_t page_length;
static __idata uint8_t list_total;

#define current_word vocab_word
static __xdata char row_text[DISPLAY_COLS + 1u];
static __xdata char page_text[DISPLAY_COLS + 1u];
static __idata uint8_t row_length;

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
  while (*text) {
    uint8_t wide = ((uint8_t)text[0] >= 0x80u && (uint8_t)text[1] >= 0x80u) ? 1u : 0u;
    uint8_t size = wide ? 2u : 1u;

    if ((uint8_t)(row_length + size) > DISPLAY_COLS) {
      break;
    }
    row_text[row_length++] = *text++;
    if (wide) {
      row_text[row_length++] = *text++;
    }
    row_text[row_length] = '\0';
  }
}

static void row_add_number(uint8_t value, uint8_t digits) {
  if (digits >= 3u) {
    row_add_digit(value / 100u);
  }
  if (digits >= 2u) {
    row_add_digit((value / 10u) % 10u);
  }
  row_add_digit(value % 10u);
}

static void row_add_page_marker(void) {
  if (page_count > 1u) {
    row_add_digit((uint8_t)(page + 1u));
    row_add("/");
    row_add_digit(page_count);
    row_add(" ");
  }
}

static void row_show(uint8_t line) {
  display_row_bytes(line, (const uint8_t *)row_text, row_length);
}

/* ------------------------------------------------------------ meaning pages */

/* Byte length of the character starting at a GB2312 string byte. */
static uint8_t ram_char_bytes(const char __xdata *text) {
  uint8_t lead = (uint8_t)text[0];
  uint8_t trail = (uint8_t)text[1];

  if (lead < 0x80u) {
    return 1u;
  }
  return (lead >= 0xa1u && lead <= 0xf7u && trail >= 0xa1u && trail <= 0xfeu) ? 2u : 1u;
}

/* Copy one page of the current meaning into page_text (16 DDRAM bytes max) and
 * report the page count. Pages never split a wide character. */
static void meaning_page(uint8_t wanted) {
  uint8_t index = 0;
  uint8_t used = 0;
  uint8_t current = 0;
  uint8_t total = 1;

  page_length = 0;
  while (current_word.meaning[index]) {
    uint8_t size = ram_char_bytes(&current_word.meaning[index]);

    if ((uint8_t)(used + size) > DISPLAY_COLS) {
      ++total;
      used = 0;
      ++current;
    }
    if (current == wanted && current < 3u) {
      uint8_t value = (uint8_t)current_word.meaning[index];

      if (size == 2u) {
        page_text[page_length++] = (char)value;
        page_text[page_length++] = current_word.meaning[index + 1u];
      } else {
        page_text[page_length++] = (char)(value < 0x20u ? ' ' : value);
      }
    }
    used += size;
    index += size;
  }
  page_text[page_length] = '\0';
  page_count = total;
  if (page >= page_count) {
    page = 0;
    page_length = 0;
  }
}

/* ------------------------------------------------------------------- screens */

static bool load_current(void) {
  bool loaded;

  if (list_errors) {
    list_total = errors_count();
    loaded = errors_read(position, &current_word);
  } else {
    list_total = quiz_total();
    loaded = quiz_read(position, &current_word);
  }
  if (!loaded) {
    return false;
  }
  meaning_page(page);
  return true;
}

static void draw_menu(void) {
  uint8_t menu = SETTINGS_MENU(settings);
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

static void draw_progress_header(void) {
  row_begin();
  row_add("[");
  row_add_number((uint8_t)(position + 1u), 3u);
  row_add("/");
  row_add_number(list_total, 3u);
  row_add("]");
  row_add(list_errors ? UI_TAG_ERROR : UI_TAG_DAILY);
  row_show(0);
}

static void draw_error_header(void) {
  row_begin();
  row_add("[");
  row_add(UI_TAG_ERROR);
  row_add_number((uint8_t)(position + 1u), 2u);
  row_add("/");
  row_add_number(list_total, 2u);
  row_add("]");
  row_show(0);
}

static void draw_study_a(void) {
  draw_progress_header();
  row_begin();
  row_add(current_word.spelling);
  row_show(1);
  row_begin();
  row_add(current_word.part);
  row_show(2);
  row_begin();
  row_add(UI_HINT_MEANING);
  row_show(3);
}

static void draw_study_b(void) {
  row_begin();
  row_add("[");
  row_add_number((uint8_t)(position + 1u), 3u);
  row_add("/");
  row_add_number(list_total, 3u);
  row_add("] ");
  row_add(current_word.part);
  row_show(0);
  row_begin();
  row_add(current_word.spelling);
  row_show(1);
  display_row_bytes(2, (const uint8_t *)page_text, page_length);
  row_begin();
  row_add_page_marker();
  row_add(UI_HINT_JUDGE);
  row_show(3);
}

static void draw_error_a(void) {
  draw_error_header();
  row_begin();
  row_add(current_word.spelling);
  row_show(1);
  row_begin();
  row_add(current_word.part);
  row_show(2);
  row_begin();
  row_add(UI_HINT_MEANING);
  row_show(3);
}

static void draw_error_b(void) {
  draw_error_header();
  row_begin();
  row_add(current_word.spelling);
  row_show(1);
  display_row_bytes(2, (const uint8_t *)page_text, page_length);
  row_begin();
  row_add_page_marker();
  row_add(UI_HINT_ERRBOOK);
  row_show(3);
}

static void draw_result(void) {
  row_begin();
  row_add(UI_RESULT_ANSWERED);
  row_add_number(quiz_answered(), 2u);
  row_add(" ");
  row_add(UI_RESULT_KNOWN);
  row_add_number(quiz_known(), 2u);
  row_show(0);

  row_begin();
  row_add(UI_RESULT_RATE);
  if (quiz_accuracy() >= 100u) {
    row_add("100");
  } else {
    row_add_number(quiz_accuracy(), 2u);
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
  case SCREEN_STUDY_A:
    draw_study_a();
    break;
  case SCREEN_STUDY_B:
    draw_study_b();
    break;
  case SCREEN_ERR_A:
    draw_error_a();
    break;
  case SCREEN_ERR_B:
    draw_error_b();
    break;
  case SCREEN_RESULT:
    draw_result();
    break;
#ifndef WORD_TESTER_SIMULATOR
  case SCREEN_IMPORT:
    draw_import();
    break;
#endif
  case SCREEN_MESSAGE:
  default:
    row_begin();
    row_add(message_text);
    row_show(3);
    break;
  }
}

/* -------------------------------------------------------------------- state */

static void mark_settings(void) {
  settings.menu_mode = SETTINGS_ENTRY(SETTINGS_MENU(settings),
                                      list_errors ? MODE_ERRORS : MODE_DAILY);
  settings.word_index = list_errors ? 0u : position;
  settings.correct = list_errors ? 0u : quiz_known();
  settings.page = page;
  settings_dirty = true;
  settings_deadline = (uint16_t)(timer_ticks() + SETTINGS_DELAY);
}

static void mark_menu(uint8_t menu) {
  settings.menu_mode = SETTINGS_ENTRY(menu, SETTINGS_MODE(settings));
  settings_dirty = true;
  settings_deadline = (uint16_t)(timer_ticks() + SETTINGS_DELAY);
}

static void flush_settings(void) {
  if (!settings_dirty) {
    return;
  }
  if ((int16_t)(timer_ticks() - settings_deadline) < 0) {
    return;
  }
  if (settings_save(&settings)) {
    settings_dirty = false;
  } else {
    settings_deadline = (uint16_t)(timer_ticks() + 50u);
  }
}

static void show_message(const char __code *text, uint16_t ticks, Screen next) {
  message_text = text;
  message_next = next;
  message_deadline = (uint16_t)(timer_ticks() + ticks);
  screen = SCREEN_MESSAGE;
  /* Only row 3 changes, so the word above stays visible without flicker. */
  row_begin();
  row_add(text);
  row_show(3);
}

static void message_expired(void) {
  screen = message_next;
  if (screen == SCREEN_STUDY_A || screen == SCREEN_STUDY_B
      || screen == SCREEN_ERR_A || screen == SCREEN_ERR_B) {
    if (!load_current()) {
      screen = SCREEN_MENU;
    }
  }
  draw_screen();
}

static void to_menu(void) {
  mark_settings();
  screen = SCREEN_MENU;
  draw_screen();
}

static void start_daily(void) {
  list_errors = false;
  if (!quiz_start(false)) {
    show_message(UI_MSG_EMPTY, MESSAGE_TICKS, SCREEN_MENU);
    return;
  }
  if (SETTINGS_MODE(settings) == MODE_DAILY && settings.word_index < quiz_total()) {
    quiz_skip_to(settings.word_index);
    position = settings.word_index;
  } else {
    quiz_restart();
    position = 0;
  }
  page = 0;
  if (!load_current()) {
    show_message(UI_MSG_EMPTY, MESSAGE_TICKS, SCREEN_MENU);
    return;
  }
  screen = SCREEN_STUDY_A;
  draw_screen();
}

static void start_errors(void) {
  list_errors = true;
  if (!errors_start()) {
    show_message(UI_MSG_EMPTY, MESSAGE_TICKS, SCREEN_MENU);
    return;
  }
  position = 0;
  page = 0;
  if (!load_current()) {
    show_message(UI_MSG_EMPTY, MESSAGE_TICKS, SCREEN_MENU);
    return;
  }
  screen = SCREEN_ERR_A;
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
    position = (uint8_t)((position + 1u) % count);
  }
  page = 0;
  mark_settings();
  load_current();
  draw_screen();
}

static void turn_page(int8_t step) {
  if (page_count <= 1u) {
    return;
  }
  if (step < 0) {
    page = (uint8_t)(page == 0u ? page_count - 1u : page - 1u);
  } else {
    page = (uint8_t)((page + 1u) % page_count);
  }
  mark_settings();
  meaning_page(page);
  draw_screen();
}

static void study_judge(bool known) {
  uint8_t next;

  if (!quiz_answer_at(position, known)) {
    show_message(UI_MSG_SAVE_FAIL, MESSAGE_TICKS, screen);
    return;
  }
  next = quiz_next_position();
  mark_settings();
  if (next >= quiz_total()) {
    screen = SCREEN_RESULT;
    page = 0;
    draw_screen();
    return;
  }
  position = next;
  page = 0;
  show_message(known ? UI_MSG_KNOWN : UI_MSG_MISSED, FEEDBACK_TICKS, SCREEN_STUDY_A);
}

static void error_judge(bool remove) {
  if (remove) {
    if (!errors_remove(position)) {
      show_message(UI_MSG_SAVE_FAIL, MESSAGE_TICKS, screen);
      return;
    }
    list_total = errors_count();
    if (list_total == 0u) {
      show_message(UI_MSG_CLEARED, MESSAGE_TICKS, SCREEN_MENU);
      return;
    }
    if (position >= list_total) {
      position = 0;
    }
    page = 0;
    show_message(UI_MSG_REMOVED, FEEDBACK_TICKS, SCREEN_ERR_A);
    return;
  }
  list_total = errors_count();
  if (list_total == 0u) {
    show_message(UI_MSG_EMPTY, MESSAGE_TICKS, SCREEN_MENU);
    return;
  }
  position = (uint8_t)((position + 1u) % list_total);
  page = 0;
  show_message(UI_MSG_KEPT, FEEDBACK_TICKS, SCREEN_ERR_A);
}

static void clear_error_book(void) {
  if (!errors_clear()) {
    show_message(UI_MSG_SAVE_FAIL, MESSAGE_TICKS, SCREEN_MENU);
    return;
  }
  show_message(UI_MSG_CLEARED, MESSAGE_TICKS, SCREEN_MENU);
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
  if (event == KEY_NONE || screen == SCREEN_MESSAGE) {
    return;
  }

  switch (screen) {
  case SCREEN_MENU: {
    uint8_t menu = SETTINGS_MENU(settings);

    if (event == KEY_UP || event == KEY_DOWN) {
      menu = (uint8_t)(event == KEY_UP ? (menu + MENU_ITEMS - 1u) % MENU_ITEMS
                                       : (menu + 1u) % MENU_ITEMS);
      mark_menu(menu);
      draw_menu();
    } else if (event == KEY_OK || event == KEY_OK_LONG) {
      if (menu == 0u) {
        start_daily();
      } else if (menu == 1u) {
        start_errors();
      } else if (menu == 2u) {
#ifndef WORD_TESTER_SIMULATOR
        start_import();
#else
        show_message(UI_MSG_IMPORT_ERR, MESSAGE_TICKS, SCREEN_MENU);
#endif
      } else {
        clear_error_book();
      }
    }
    break;
  }
  case SCREEN_STUDY_A:
    if (event == KEY_OK || event == KEY_OK_LONG) {
      page = 0;
      screen = SCREEN_STUDY_B;
      mark_settings();
      load_current();
      draw_screen();
    } else if (event == KEY_CANCEL) {
      to_menu();
    } else if (event == KEY_UP || event == KEY_DOWN) {
      move_word(event == KEY_UP ? -1 : 1);
    }
    break;
  case SCREEN_STUDY_B:
    if (event == KEY_OK) {
      study_judge(true);
    } else if (event == KEY_CANCEL) {
      study_judge(false);
    } else if (event == KEY_CANCEL_LONG) {
      to_menu();
    } else if (event == KEY_UP || event == KEY_DOWN) {
      turn_page(event == KEY_UP ? -1 : 1);
    }
    break;
  case SCREEN_ERR_A:
    if (event == KEY_OK || event == KEY_OK_LONG) {
      page = 0;
      screen = SCREEN_ERR_B;
      load_current();
      draw_screen();
    } else if (event == KEY_CANCEL) {
      to_menu();
    } else if (event == KEY_UP || event == KEY_DOWN) {
      move_word(event == KEY_UP ? -1 : 1);
    }
    break;
  case SCREEN_ERR_B:
    if (event == KEY_OK) {
      error_judge(true);
    } else if (event == KEY_CANCEL) {
      error_judge(false);
    } else if (event == KEY_CANCEL_LONG) {
      to_menu();
    } else if (event == KEY_UP || event == KEY_DOWN) {
      turn_page(event == KEY_UP ? -1 : 1);
    }
    break;
  case SCREEN_RESULT:
    if (event == KEY_OK || event == KEY_OK_LONG) {
      quiz_restart();
      position = 0;
      page = 0;
      load_current();
      screen = SCREEN_STUDY_A;
      mark_settings();
      draw_screen();
    } else if (event == KEY_CANCEL || event == KEY_CANCEL_LONG) {
      to_menu();
    }
    break;
#ifndef WORD_TESTER_SIMULATOR
  case SCREEN_IMPORT:
    if (event == KEY_CANCEL) {
      serial_vocab_cancel();
      show_message(UI_MSG_ABORTED, MESSAGE_TICKS, SCREEN_MENU);
    }
    break;
#endif
  default:
    break;
  }
}

void main(void) {
  KeyEvent event;

  key_init();
  timer_init();
  lcd_init();
  display_invalidate();
  error_log_init();
  vocab_init();
  settings_load(&settings);
#ifndef WORD_TESTER_SIMULATOR
  uart_init();
  serial_vocab_init();
#endif
  screen = SCREEN_MENU;
  draw_screen();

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
    if (screen == SCREEN_MESSAGE && (int16_t)(timer_ticks() - message_deadline) >= 0) {
      message_expired();
    }
    flush_settings();
  }
}
