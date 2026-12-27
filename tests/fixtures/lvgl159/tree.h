#pragma once
struct Session;
struct Click { int slot, generation, code; };
typedef void (*Notify)(void *, const struct Click *);
struct Session *treeStart(Notify notify, void *context);
void treeStop(struct Session *, void (*done)(void *), void *context);
int treeCurrent(struct Session *, int slot, int generation);

int treeBuild(void);
int treeLabel(int generation, const char *text);
int treeTick(int x, int y, int pressed);
int treeDelete(int generation);
int treeWrite(void);
int treeClickCode(void);
int treeBalanced(void);
