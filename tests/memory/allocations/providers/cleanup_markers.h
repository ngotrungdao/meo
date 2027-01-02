#pragma once

#include <stdint.h>
void probeNumber(int64_t n);

/* Keep observations independent of the failing Meo allocator. */
void probeTrue(void);
void probeFalse(void);
void probeCaught(void);
void probeDone(void);
void probeStorage(void);
void probeCleanup(void);
void probeRecovered(void);
void probeText(void);
void probeFirst(void);
void probeSecond(void);
void probeWorkerCleanup(void);
