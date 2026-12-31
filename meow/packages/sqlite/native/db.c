/* A connection owns one statement. No SQLite pointer or borrowed row escapes. */
#include "db.h"
#include "sqlite3.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    sqlite3 *db;
    sqlite3_stmt *stmt;
    int state;
} Database;

uint8_t *db_new(void) { return calloc(1, sizeof(Database)); }

int64_t db_finish(void *owner) {
    Database *d = owner;
    int code = sqlite3_finalize(d->stmt);
    d->stmt = NULL;
    d->state = 0;
    return code;
}

void db_drop(uint8_t *owner) {
    if (!owner) return;
    Database *d = (Database *)owner;
    db_finish(d);
    if (d->db && sqlite3_close(d->db) != SQLITE_OK) abort();
    free(d);
}

int64_t db_open(void *owner, const char *path) {
    Database *d = owner;
    if (!path || !*path || d->db) return SQLITE_MISUSE;
    return sqlite3_open_v2(path, &d->db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL);
}

int64_t db_prepare(void *owner, const char *sql) {
    Database *d = owner;
    if (!d->db || d->stmt || !sql) return SQLITE_MISUSE;
    const char *tail;
    int code = sqlite3_prepare_v2(d->db, sql, -1, &d->stmt, &tail);
    if (code) return code;
    if (!d->stmt || tail[strspn(tail, " \t\r\n")]) {
        db_finish(d);
        return SQLITE_MISUSE;
    }
    return 0;
}

int64_t db_bind(void *owner, int64_t index, int64_t kind, int64_t value, const char *text) {
    Database *d = owner;
    if (!d->stmt || d->state) return SQLITE_MISUSE;
    if (index < 1 || index > sqlite3_bind_parameter_count(d->stmt)) return SQLITE_RANGE;
    if (kind == 0) return sqlite3_bind_null(d->stmt, (int)index);
    if (kind == 1) return sqlite3_bind_int64(d->stmt, (int)index, value);
    return sqlite3_bind_text(d->stmt, (int)index, text, -1, SQLITE_TRANSIENT);
}

int64_t db_step(void *owner) {
    Database *d = owner;
    if (!d->stmt || (d->state && d->state != SQLITE_ROW)) return SQLITE_MISUSE;
    return d->state = sqlite3_step(d->stmt);
}

int64_t db_reset(void *owner) {
    Database *d = owner;
    if (!d->stmt) return SQLITE_MISUSE;
    int code = sqlite3_reset(d->stmt);
    d->state = 0;
    int cleared = sqlite3_clear_bindings(d->stmt);
    return code ? code : cleared;
}

static int column(Database *d, int64_t i) {
    if (d->state != SQLITE_ROW) return -SQLITE_MISUSE;
    if (i < 0 || i >= sqlite3_column_count(d->stmt)) return -SQLITE_RANGE;
    return sqlite3_column_type(d->stmt,(int)i);
}

struct DbInt db_integer(void *owner, int64_t i) {
    Database *d = owner;
    int type = column(d,i);
    if (type == SQLITE_INTEGER) return (struct DbInt){0,sqlite3_column_int64(d->stmt,(int)i)};
    if (type == SQLITE_NULL) return (struct DbInt){-1,0};
    return (struct DbInt){type < 0 ? -type : SQLITE_MISMATCH,0};
}

int64_t db_string(void *owner, int64_t i, void *buffer, int64_t capacity) {
    Database *d = owner;
    int type = column(d,i);
    if (type == SQLITE_NULL) return -1;
    if (type != SQLITE_TEXT) return type < 0 ? type : -SQLITE_MISMATCH;
    const unsigned char *p = sqlite3_column_text(d->stmt,(int)i);
    if (!p) return -SQLITE_NOMEM;
    int n = sqlite3_column_bytes(d->stmt,(int)i);
    if (n > capacity) return -SQLITE_TOOBIG;
    if (n) memcpy(buffer,p,(size_t)n);
    return n;
}
