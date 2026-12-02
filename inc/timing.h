#ifndef TIMING_H
#define TIMING_H

/* All waiting times live here, grouped by how dangerous it is to change them.
 *
 *   section 1  LCD controller timing  - from the HS12864-15C datasheet (20150625)
 *                                       chapters 5.5 and 7.4. Never shorten.
 *   section 2  key scanning           - 10 ms system tick based
 *   section 3  UI prompts             - tunable by feel
 *   section 4  bring-up test images   - only the diagnostic firmwares
 */

/* --- 1. LCD controller: datasheet values, do not shorten ------------------ */

#define LCD_POWER_ON_MS     40u  /* > 40 ms between VDD and reset release   */
#define LCD_RESET_LOW_MS     2u  /* RST# low pulse width                    */
#define LCD_RESET_WAIT_MS    1u  /* > 100 us after RST# goes high           */
#define LCD_INIT_WAIT_MS     1u  /* > 100 us / > 37 us between init commands */
#define LCD_CLEAR_WAIT_MS   10u  /* > 10 ms after 0x01 (clear display)      */
#define LCD_CMD_WAIT_US     72u  /* instruction execution time (1.6 ms clear)*/
#define LCD_BYTE_WAIT_MS     2u  /* datasheet serial sample: 2 ms per byte  */

/* --- 2. Keys: 10 ms Timer0 tick ------------------------------------------ */

#define KEY_DEBOUNCE_MS      20u
#define KEY_LONG_PRESS_MS   800u
#define KEY_DEBOUNCE_TICKS   (KEY_DEBOUNCE_MS / 10u)
#define KEY_LONG_PRESS_TICKS (KEY_LONG_PRESS_MS / 10u)

/* --- 3. UI prompts: judgement results and information messages ------------ */

#define UI_FEEDBACK_TICKS   100u /* 1.0 s: known / missed / removed / kept */
#define UI_MESSAGE_TICKS    150u /* 1.5 s: cleared / empty / save failed ... */
#define UI_INPUT_LOCK_TICKS  15u /* 150 ms: swallow a double press after a judgement */

/* --- 4. Bring-up images only --------------------------------------------- */

#define TEST_FEEDBACK_TICKS   3u /* 30 ms, keeps the s51 script fast        */
#define TEST_MESSAGE_TICKS   10u /* 100 ms                                   */
#define TEST_LOCK_TICKS       1u
#define TEST_PHASE_MS      1000u /* pantest black/blank alternation period   */
#define TEST_KEY_POLL_MS    100u /* uarttest key polling interval            */

#endif
