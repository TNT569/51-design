/* Minimal SDCC keyword shim so the storage and protocol modules can also be
 * compiled with a host compiler for `make hosttest`. */
#ifndef SDCC_COMPAT_H
#define SDCC_COMPAT_H

#ifndef __SDCC
#define __xdata
#define __idata
#define __code
#define __critical
#define __reentrant
#define __interrupt(n)
#define __at(address)
#endif

#endif
