#ifndef MEMSPACE_H
#define MEMSPACE_H

/* Buffer placement.
 *
 * AT89C52 has 256 bytes of RAM (128 direct + 128 indirect) and NO on-chip
 * MOVX memory: __xdata reads would hit an absent external bus and return 0xFF.
 * STC89C52RC adds 256 bytes of AUXRAM behind MOVX, so __xdata is fine there.
 *
 * Build with -DWORD_TESTER_NO_XRAM for the AT89C52 image (`make sim`): every
 * buffer moves to idata and the row shadow is compiled out. */
#ifdef WORD_TESTER_NO_XRAM
#define BUFFER_SPACE __idata
#else
#define BUFFER_SPACE __xdata
#endif

#endif
