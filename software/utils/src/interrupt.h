/* Ctrl+C flag: set by the signal handler (or a test), polled by the link. */
#ifndef DIGMO_INTERRUPT_H
#define DIGMO_INTERRUPT_H

#include <signal.h>

extern volatile sig_atomic_t digmo_interrupted;

#endif
