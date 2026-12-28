#ifndef MEO_STD_TOML_H
#define MEO_STD_TOML_H
#undef MALLOC
#undef REALLOC
#undef FREE
#undef DO

typedef struct {
    meo_pkg_toml_result_t result;
    char source[];
} MeoConfig;

static uint8_t *meoConfigParse(const void *input, int64_t size) {
    if (size < 0 || size > INT32_MAX-47) return NULL;
    MeoConfig *doc = calloc(1, sizeof *doc + (size_t)size + 1);
    if (!doc) return NULL;
    memcpy(doc->source, input, size);
    if (memchr(input, 0, size)) strcpy(doc->result.errmsg, "NUL byte");
    else doc->result = meo_pkg_toml_parse(doc->source, (int)size);
    return (uint8_t *)doc;
}

static void meoConfigDrop(uint8_t *raw) {
    MeoConfig *doc = (MeoConfig *)raw;
    if (doc) {
        meo_pkg_toml_free(doc->result);
        free(doc);
    }
}

static int64_t meoConfigBytes(const char *data, size_t n, void *out, int64_t cap) {
    if (n && cap >= 0 && (uint64_t)cap >= n) memcpy(out, data, n);
    return (int64_t)n;
}

// Slash-separated paths. ~0 and ~1 escape a tilde and slash respectively.
static int meoConfigEqual(const char *key, int len, const char *path, size_t n) {
    int pos = 0;
    for (size_t i = 0; i < n; ++i) {
        char c = path[i];
        if (c == '~') {
            if (++i == n || (path[i] != '0' && path[i] != '1')) return -1;
            c = path[i] == '0' ? '~' : '/';
        }
        if (pos == len || key[pos++] != c) return 0;
    }
    return pos == len;
}

static double meoConfigDouble(const void *bytes) {
    double value;
    memcpy(&value, bytes, sizeof value);
    return value;
}

static int64_t meoConfigRead(void *state, const void *path, int64_t n, int64_t mode,
                             int64_t index, void *out, int64_t cap) {
    MeoConfig *doc = state;
    if (!doc || n < 0) return -3;
    if (mode == 7) return doc->result.key_start;
    if (mode == 8) return doc->result.key_size;
    if (!mode) {
        if (doc->result.ok) return 0;
        const char *error = doc->result.errmsg[0] ? doc->result.errmsg : "parse failed";
        return meoConfigBytes(error, strlen(error), out, cap);
    }
    if (!doc->result.ok) return -3;
    const char *p = path;
    meo_pkg_toml_datum_t d = doc->result.toptab;
    for (int64_t i = 0; i < n;) {
        if (p[i++] != '/') return -3;
        int64_t start = i;
        while (i < n && p[i] != '/') ++i;
        if (d.type == TOML_TABLE) {
            int k = 0;
            for (; k < d.u.tab.size; ++k) {
                int eq = meoConfigEqual(d.u.tab.key[k], d.u.tab.len[k], p+start, i-start);
                if (eq < 0) return -3;
                if (eq) break;
            }
            if (k == d.u.tab.size) return -1;
            d = d.u.tab.value[k];
        } else if (d.type == TOML_ARRAY) {
            if (start == i) return -3;
            int64_t at = 0;
            for (int64_t j = start; j < i; ++j) {
                if (p[j] < '0' || p[j] > '9') return -3;
                at = at*10 + p[j]-'0';
                if (at >= d.u.arr.size) return -1;
            }
            d = d.u.arr.elem[at];
        } else return -2;
    }
    const char *value = NULL;
    char number[32];
    if (mode == 1) {
        if (d.type == TOML_STRING) value = "string";
        if (d.type == TOML_BOOLEAN) value = "bool";
        if (d.type == TOML_INT64) value = "int64";
        if (d.type == TOML_FP64) value = "float64";
        if (d.type == TOML_DATE) value = "date";
        if (d.type == TOML_TIME) value = "time";
        if (d.type == TOML_DATETIME) value = "datetime";
        if (d.type == TOML_DATETIMETZ) value = "offset-datetime";
        if (d.type == TOML_ARRAY) value = "array";
        if (d.type == TOML_TABLE) value = "table";
    } else if (mode == 9 && d.type == TOML_FP64) {
        return meoConfigBytes((const char *)&d.u.fp64, sizeof d.u.fp64, out, cap);
    } else if (mode == 10 && (d.type == TOML_DATE || d.type == TOML_TIME ||
               d.type == TOML_DATETIME || d.type == TOML_DATETIMETZ)) {
        const int parts[] = {d.u.ts.year, d.u.ts.month, d.u.ts.day, d.u.ts.hour,
                             d.u.ts.minute, d.u.ts.second, d.u.ts.usec, d.u.ts.tz};
        if (index < 0 || index >= 8) return -3;
        snprintf(number, sizeof number, "%d", parts[index]);
        value = number;
    } else if (mode == 2 && d.type == TOML_STRING) {
        return meoConfigBytes(d.u.str.ptr, d.u.str.len, out, cap);
    } else if (mode == 3 && d.type == TOML_INT64) {
        snprintf(number, sizeof number, "%lld", (long long)d.u.int64);
        value = number;
    } else if (mode == 4 && d.type == TOML_BOOLEAN) {
        value = d.u.boolean ? "true" : "false";
    } else if (mode == 5 && (d.type == TOML_ARRAY || d.type == TOML_TABLE)) {
        snprintf(number, sizeof number, "%d", d.type == TOML_TABLE ? d.u.tab.size : d.u.arr.size);
        value = number;
    } else if (mode == 6 && d.type == TOML_TABLE) {
        if (index < 0 || index >= d.u.tab.size) return -1;
        return meoConfigBytes(d.u.tab.key[index], d.u.tab.len[index], out, cap);
    }
    if (!value) return -2;
    return meoConfigBytes(value, strlen(value), out, cap);
}
#endif
