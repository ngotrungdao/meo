#ifndef MEO_NATIVE_MACOS_SIGNALS_H
#define MEO_NATIVE_MACOS_SIGNALS_H
#include <signal.h>

/* The single-threaded archive driver owns this guard for the entire
   operation, including the intervals between child processes. */
typedef struct {
    sigset_t signals, previous_mask;
    struct sigaction previous[4];
    unsigned installed;
    int masked;
} MacStreamSignals;

int meo_macos_archive_begin(MacStreamSignals *guard);
int meo_macos_archive_interrupted(void);
int meo_macos_archive_end(MacStreamSignals *guard);
#endif
