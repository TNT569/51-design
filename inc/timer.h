#ifndef TIMER_H
#define TIMER_H

#include <stdint.h>

void timer_init(void);
void timer0_isr(void) __interrupt(1);
void timer_delay_ticks(uint16_t ticks);
void delay_ms(uint16_t ms);

/* Free running 10 ms tick counter, used for timeouts and feedback delays. */
uint16_t timer_ticks(void);

/* 11.0592 MHz / 12 gives 576 timer ticks per 625 microseconds. */
#define delay_us(us) timer_delay_ticks(((us) * 576ul + 624ul) / 625ul)

#endif
