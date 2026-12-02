#ifndef KEY_H
#define KEY_H

typedef enum {
  KEY_NONE,
  KEY_UP,
  KEY_DOWN,
  KEY_OK,
  KEY_CANCEL,
  KEY_UP_LONG,
  KEY_DOWN_LONG,
  KEY_OK_LONG,
  KEY_CANCEL_LONG
} KeyEvent;

void key_init(void);
void key_scan(void);
KeyEvent key_next(void);
void key_flush(void);

#endif
