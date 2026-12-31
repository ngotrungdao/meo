#ifndef MEO_DATABASE_H
#define MEO_DATABASE_H
#include <stdint.h>
struct DbInt { int64_t code, value; };
uint8_t *db_new(void);
void db_drop(uint8_t *owner);
int64_t db_open(void *owner, const char *path);
int64_t db_prepare(void *owner, const char *sql);
int64_t db_bind(void *owner, int64_t index, int64_t kind, int64_t value, const char *text);
int64_t db_step(void *owner);
int64_t db_finish(void *owner);
int64_t db_reset(void *owner);
struct DbInt db_integer(void *owner, int64_t index);
int64_t db_string(void *owner, int64_t index, void *buffer, int64_t capacity);
#endif
