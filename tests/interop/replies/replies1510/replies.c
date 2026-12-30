#include "replies.h"
#include <limits.h>

enum { KEEP_GOING, STOP, SNAPSHOT };
struct Visit {
    int policy, calls, digits[4];
};

/* sqlite3_exec borrows this stack context for the call. The column
   pointers are valid only during this invocation. Never store them. */
static int visit(void *context, int columns, char **row, char **names) {
    struct Visit *v = context;
    (void)names;
    if (v->calls == INT_MAX) return 1;
    ++v->calls;
    if (v->policy == KEEP_GOING) return 0;
    if (v->policy == STOP) return 1;
    if (v->calls > 4 || columns != 1 || !row || !row[0] ||
        row[0][0] < '0' || row[0][0] > '9' || row[0][1]) return 1;
    v->digits[v->calls - 1] = row[0][0] - '0';
    return 0;
}

int visit_rows(sqlite3 *db, const char *query, int policy, int *output) {
    struct Visit v = {policy, 0, {0}};
    if (policy < KEEP_GOING || policy > SNAPSHOT) return SQLITE_MISUSE;
    int status = sqlite3_exec(db, query, visit, &v, 0);
    if (sqlite3_next_stmt(db, 0) || (policy == STOP && v.calls != 1)) return SQLITE_ERROR;
    if (status != SQLITE_OK) return status;
    int result = v.calls;
    if (policy == SNAPSHOT) {
        result = 0;
        for (int i = 0; i < v.calls; ++i) result = result * 10 + v.digits[i];
    }
    *output = result;
    return SQLITE_OK;
}
