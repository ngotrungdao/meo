#pragma once
#include <stdint.h>
struct Board;
struct Board *boardOpen(void);
void boardClose(struct Board *);
int boardBuild(struct Board *, int64_t, const char *);
int boardRead(struct Board *, int);
int boardRemove(struct Board *, int);
int boardState(struct Board *);
int boardTrace(void);
int boardLive(void);
void boardFail(int);
