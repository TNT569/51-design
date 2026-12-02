#include "key.h"

#include "common.h"
#include "reg52.h"

#define DEBOUNCE_TICKS 2u
#define LONG_PRESS_TICKS 80u
#define EVENT_QUEUE_SIZE 8u
#define EVENT_QUEUE_MASK (EVENT_QUEUE_SIZE - 1u)

/* Index = P1 bit. Order must stay in sync with KEY_BIT_* in common.h:
 * P1.0 = KEY4 = Cancel, P1.1 = KEY3 = OK, P1.2 = KEY2 = Down, P1.3 = KEY1 = Up. */
static const __code KeyEvent short_events[KEY_COUNT] = {
  KEY_CANCEL, KEY_OK, KEY_DOWN, KEY_UP
};
static const __code KeyEvent long_events[KEY_COUNT] = {
  KEY_CANCEL_LONG, KEY_OK_LONG, KEY_DOWN_LONG, KEY_UP_LONG
};

static __idata unsigned char stable;
static __idata unsigned char changes[KEY_COUNT];
static __idata unsigned char held[KEY_COUNT];
static volatile __idata unsigned char events[EVENT_QUEUE_SIZE];
static volatile __idata unsigned char head;
static volatile __idata unsigned char tail;

void key_init(void) {
  KEY_PORT |= KEY_MASK;
}

static void enqueue(KeyEvent event) {
  unsigned char next = (head + 1u) & EVENT_QUEUE_MASK;

  if (next != tail) {
    events[head] = (unsigned char)event;
    head = next;
  }
}

void key_scan(void) {
  unsigned char pressed = (unsigned char)(~KEY_PORT) & KEY_MASK;
  unsigned char mask = 1u;
  unsigned char index;

  for (index = 0; index < KEY_COUNT; ++index, mask <<= 1) {
    if ((pressed ^ stable) & mask) {
      if (++changes[index] == DEBOUNCE_TICKS) {
        changes[index] = 0;
        stable ^= mask;
        if (pressed & mask) {
          held[index] = 0;
        } else if (held[index] < LONG_PRESS_TICKS) {
          enqueue(short_events[index]);
        }
      }
    } else {
      changes[index] = 0;
      if ((stable & mask) && held[index] < LONG_PRESS_TICKS) {
        if (++held[index] == LONG_PRESS_TICKS) {
          enqueue(long_events[index]);
        }
      }
    }
  }
}

KeyEvent key_next(void) {
  KeyEvent event;

  if (tail == head) {
    return KEY_NONE;
  }
  event = (KeyEvent)events[tail];
  tail = (tail + 1u) & EVENT_QUEUE_MASK;
  return event;
}

void key_flush(void) {
  __critical {
    tail = head;
  }
}
