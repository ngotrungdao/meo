#ifndef DEFERRED165_H
#define DEFERRED165_H
#include <stdint.h>
struct Port;
struct Port *openPort(int mode);
void closePort(struct Port *port);
int samplePort(const struct Port *port);
int waitingPort(void);
int releasedPorts(void);
uint64_t reserveSlot(const struct Port *, int64_t, uint8_t **);
int submitSlot(const struct Port *, uint64_t, int64_t, int);
int nextSlot(const struct Port *, uint64_t, uint64_t *, int64_t *);
void cancelSlot(const struct Port *, uint64_t);
void drainSlot(const struct Port *, uint64_t);
void retireSlot(const struct Port *, uint64_t);
#endif
