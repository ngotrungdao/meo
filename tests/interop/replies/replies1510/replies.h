#ifndef REPLIES_H
#define REPLIES_H
#include "sqlite3.h"

int visit_rows(sqlite3 *db, const char *query, int policy, int *output);
#endif
