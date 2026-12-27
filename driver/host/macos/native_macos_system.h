#ifndef MEO_NATIVE_MACOS_SYSTEM_H
#define MEO_NATIVE_MACOS_SYSTEM_H

#include "native_macos_sdk.h"
#include <errno.h>
#include <limits.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* Accept only the SDK's flat TAPI v4 umbrella. Letting ld read the original
   file would also let it look up reexports on disk. All names below borrow
   the same snapshot. Only a newly written, path-free export list escapes. */
typedef struct {
    char *cursor;
    char **names;
    size_t capacity, libraries, count;
} MacSystemTapi;

static char *mac_tapi_field(MacSystemTapi *t, const char *key) {
    size_t n = strlen(key);
    if (strncmp(t->cursor, key, n)) return NULL;
    char *value = t->cursor + n;
    if (*value && *value != ' ' && *value != '\n') return NULL;
    while (*value == ' ') ++value;
    char *end = strchr(value, '\n');
    if (!end) return NULL;
    t->cursor = end + 1;
    while (end > value && end[-1] == ' ') --end;
    *end = 0;
    return value;
}

static int mac_tapi_exact(MacSystemTapi *t, const char *key, const char *expected) {
    const char *field = mac_tapi_field(t, key);
    return field && !strcmp(field, expected);
}

static int mac_tapi_version(const char *s) {
    for (unsigned i = 0; s && i < 3; ++i) {
        unsigned part = 0;
        if (*s < '0' || *s > '9') return 0;
        do {
            part = part * 10 + (unsigned)(*s++ - '0');
            if (part > (i ? 255u : 65535u)) return 0;
        } while (*s >= '0' && *s <= '9');
        if (!*s) return 1;
        if (*s++ != '.') return 0;
    }
    return 0;
}

static int mac_tapi_identifier(const char *s) {
    if (!*s || (*s >= '0' && *s <= '9')) return 0;
    return !s[strspn(s, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")];
}

static int mac_tapi_child(const char *s) {
    static const char prefix[] = "'/usr/lib/system/lib";
    if (strncmp(s, prefix, sizeof(prefix) - 1)) return 0;
    s += sizeof(prefix) - 1;
    size_t n = strspn(s, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_");
    return n && !strcmp(s + n, ".dylib'");
}

/* Legacy deployment hints, Darwin suffixed aliases, Objective-C classes
   and weak definitions must never become strong C symbols. */
static int mac_tapi_alias(char *s) {
    size_t n = strlen(s);
    if (n < 4 || s[0] != '\'' || s[n-1] != '\'') return 0;
    s[n-1] = 0;
    ++s;
    if (!strncmp(s, "$ld$hide$os10.", 14) || !strncmp(s, "$ld$weak$os10.", 14)) {
        s += 14;
        size_t digits = strspn(s, "0123456789");
        if (!digits || s[digits] != '$') return 0;
        s += digits + 1;
    } else if (*s == 'R') {
        size_t digits = strspn(s + 1, "0123456789");
        if (!digits || strncmp(s + 1 + digits, "$_", 2)) return 0;
    } else if (*s != '_' || !strchr(s, '$')) return 0;
    size_t length = strspn(s, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_$");
    return length && !s[length];
}

enum MacTapiField { MAC_TAPI_TARGET, MAC_TAPI_LIBRARY, MAC_TAPI_EXPORT, MAC_TAPI_SKIP };
enum { MAC_TAPI_ARM = 3 };

/* Some Apple system stubs advertise only arm64e. Prefer an explicit
   arm64 slice, never union two different architectures' exports. */
static unsigned mac_tapi_arm_slice(unsigned targets) {
    return (targets & 1u) ? 1u : (targets & 2u);
}

static int mac_tapi_list(MacSystemTapi *t, char *s, enum MacTapiField kind, unsigned mask) {
    static const char *const targets[] = {
        "arm64-macos", "arm64e-macos", "arm64e.x1-macos", "x86_64-macos", "x86_64h-macos",
        "arm64-maccatalyst", "arm64e-maccatalyst", "arm64e.x1-maccatalyst",
        "x86_64-maccatalyst", "x86_64h-maccatalyst"
    };
    unsigned found = 0;
    if (!s || *s++ != '[') return 0;
    for (;;) {
        while (*s == ' ') ++s;
        char *end = s + strcspn(s, ",]");
        int last = *end == ']';
        if (!*end || (last && end[1])) return 0;
        char *next = end + 1;
        while (end > s && end[-1] == ' ') --end;
        if (end == s) return 0;
        *end = 0;
        if (kind == MAC_TAPI_TARGET) {
            size_t i = 0;
            while (i < sizeof(targets) / sizeof(*targets) && strcmp(s, targets[i])) ++i;
            if (i == sizeof(targets) / sizeof(*targets) || (found & (1u << i))) return 0;
            found |= 1u << i;
        } else if (kind == MAC_TAPI_LIBRARY) {
            if (!mac_tapi_child(s) || t->count == t->capacity) return 0;
            for (size_t i = 0; i < t->count; ++i)
                if (!strcmp(s, t->names[i])) return 0;
            t->names[t->count++] = s;
        } else if (*s == '\'') {
            if (!mac_tapi_alias(s)) return 0;
        } else {
            if (!mac_tapi_identifier(s)) return 0;
            if (kind == MAC_TAPI_EXPORT && (mask & MAC_TAPI_ARM)) {
                if ((*s != '_' || !mac_tapi_identifier(s + 1)) &&
                    strcmp(s, "dyld_stub_binder") && strcmp(s, "mcount")) return 0;
                if (t->count == t->capacity) return 0;
                t->names[t->count++] = s;
            }
        }
        if (last) return kind == MAC_TAPI_TARGET ? (int)found : 1;
        s = next;
    }
}

static unsigned mac_tapi_group(MacSystemTapi *t, unsigned targets) {
    unsigned mask = (unsigned)mac_tapi_list(t, mac_tapi_field(t, "  - targets:"), MAC_TAPI_TARGET, 0);
    return (mask & ~targets) ? 0 : mask;
}

static int mac_tapi_exports(MacSystemTapi *t, unsigned targets) {
    do {
        unsigned mask = mac_tapi_group(t, targets);
        if (!mask || !mac_tapi_list(t, mac_tapi_field(t, "    symbols:"), MAC_TAPI_EXPORT, mask & mac_tapi_arm_slice(targets)))
            return 0;
        char *extra = mac_tapi_field(t, "    objc-classes:");
        if (extra && !mac_tapi_list(t, extra, MAC_TAPI_SKIP, 0)) return 0;
        extra = mac_tapi_field(t, "    weak-symbols:");
        if (extra && !mac_tapi_list(t, extra, MAC_TAPI_SKIP, 0)) return 0;
    } while (!strncmp(t->cursor, "  - targets:", 12));
    return 1;
}

static int mac_tapi_compare(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

/* Validated version components use Mach-O's 16.8.8 representation. */
static unsigned mac_tapi_packed(const char *s) {
    unsigned result = 0;
    for (unsigned i = 0; i < 3; ++i) {
        unsigned part = 0;
        while (*s >= '0' && *s <= '9') part = part * 10 + (unsigned)(*s++ - '0');
        result = (result << 8) | part;
        if (*s == '.') ++s;
    }
    return result;
}

/* Export names and install name have already passed the input grammar.
   Keep the exact set used to write the stub through final verification. */
static int mac_tapi_emit(const char *name, const char *version, const char *compat,
                         char **symbols, size_t count, MacSdkStub *out) {
    if (!count) return 0;
    static const char header[] =
        "--- !tapi-tbd\ntbd-version: 4\ntargets: [ arm64-macos ]\n"
        "install-name: '%s'\ncurrent-version: %s\n"
        "compatibility-version: %s\nexports:\n  - targets: [ arm64-macos ]\n    symbols: [ ";
    static const char footer[] = " ]\n...\n";
    int n = snprintf(NULL, 0, header, name, version, compat);
    if (n <= 0) return 0;
    size_t capacity = (size_t)n + sizeof(footer);
    for (size_t i = 0; i < count; ++i) {
        size_t length = strlen(symbols[i]);
        if (length > SIZE_MAX - 2 || capacity > SIZE_MAX - length - 2 ||
            (i && !strcmp(symbols[i-1], symbols[i]))) return 0;
        capacity += length + 2;
    }
    char *stub = malloc(capacity);
    if (!stub) return 0;
    if (snprintf(stub, capacity, header, name, version, compat) != n) {
        free(stub);
        return 0;
    }
    char *p = stub + n;
    for (size_t i = 0; i < count; ++i) {
        if (i) { *p++ = ','; *p++ = ' '; }
        size_t length = strlen(symbols[i]);
        memcpy(p, symbols[i], length);
        p += length;
    }
    memcpy(p, footer, sizeof(footer));
    out->size = (size_t)(p - stub) + sizeof(footer) - 1;
    out->data = (unsigned char *)stub;
    if (count > SIZE_MAX / sizeof(*out->exports) ||
        !(out->exports = malloc(count * sizeof(*out->exports))) ||
        !(out->strings = malloc(capacity))) {
        mac_free_sdk_stub(out);
        return 0;
    }
    out->name = strcpy(out->strings, name);
    p = out->strings + strlen(name) + 1;
    for (size_t i = 0; i < count; ++i) {
        out->exports[i] = strcpy(p, symbols[i]);
        p += strlen(p) + 1;
    }
    out->count = count;
    out->current = mac_tapi_packed(version);
    out->compatibility = mac_tapi_packed(compat);
    return 1;
}

static int mac_tapi_project(MacSystemTapi *t, MacSdkStub *out) {
    const char *version = NULL, *compat = NULL;
    for (size_t index = 0; index <= t->libraries; ++index) {
        if (!mac_tapi_exact(t, "--- !tapi-tbd", "") || !mac_tapi_exact(t, "tbd-version:", "4")) return 0;
        unsigned targets = (unsigned)mac_tapi_list(t, mac_tapi_field(t, "targets:"), MAC_TAPI_TARGET, 0);
        char *name = mac_tapi_field(t, "install-name:");
        char *current = mac_tapi_field(t, "current-version:");
        char *compatibility = mac_tapi_field(t, "compatibility-version:");
        if (!(targets & MAC_TAPI_ARM) || !name || (current && !mac_tapi_version(current)) ||
            (compatibility && !mac_tapi_version(compatibility))) return 0;
        if (!index) {
            version = current;
            compat = compatibility;
            if (!version || strcmp(name, "'/usr/lib/libSystem.B.dylib'") ||
                !mac_tapi_exact(t, "reexported-libraries:", "") ||
                !(mac_tapi_group(t, targets) & mac_tapi_arm_slice(targets)) ||
                !mac_tapi_list(t, mac_tapi_field(t, "    libraries:"), MAC_TAPI_LIBRARY, 0))
                return 0;
            t->libraries = t->count;
        } else {
            /* Every child is named exactly once and must be a leaf.
               This also excludes cycles and unresolved indirect imports. */
            size_t i = 0;
            while (i < t->libraries && (!t->names[i] || strcmp(name, t->names[i]))) ++i;
            if (i == t->libraries || !mac_tapi_exact(t, "parent-umbrella:", "") ||
                !(mac_tapi_group(t, targets) & mac_tapi_arm_slice(targets)) ||
                !mac_tapi_exact(t, "    umbrella:", "System")) return 0;
            t->names[i] = NULL;
        }
        if (!mac_tapi_exact(t, "exports:", "") || !mac_tapi_exports(t, targets)) return 0;
        /* A symbol-only reexport (e.g. memcpy) has no file dependency. */
        if (!strncmp(t->cursor, "reexports:", 10) &&
            (!mac_tapi_exact(t, "reexports:", "") || !mac_tapi_exports(t, targets))) return 0;
    }
    if (!mac_tapi_exact(t, "...", "") || *t->cursor || t->count == t->libraries) return 0;
    char **symbols = t->names + t->libraries;
    size_t count = t->count - t->libraries;
    qsort(symbols, count, sizeof(*symbols), mac_tapi_compare);
    return mac_tapi_emit("/usr/lib/libSystem.B.dylib", version, compat ? compat : "1", symbols, count, out);
}

/* Resolve the SDK's own symlinks first, then open only a canonical file
   inside the selected SDK. Failed reads never publish a partial snapshot. */
static int mac_tapi_path(const char *sdk, const char *candidate, char path[PATH_MAX]) {
    char root[PATH_MAX];
    return realpath(sdk, root) && realpath(candidate, path) &&
           !strncmp(path, root, strlen(root)) && path[strlen(root)] == '/';
}

static int mac_read_tapi(const char *path, MacSystemTapi *t, char **storage) {
    char *snapshot = NULL;
    int fd = -1, flags = O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW;
    struct stat info;
#ifdef O_NOFOLLOW_ANY
    /* Darwin treats the two no-follow modes as mutually exclusive. */
    flags = (flags & ~O_NOFOLLOW) | O_NOFOLLOW_ANY;
#endif
    fd = open(path, flags);
    if (fd < 0 || fstat(fd, &info) || !S_ISREG(info.st_mode) || info.st_size <= 0 ||
        (uintmax_t)info.st_size > SIZE_MAX - 1 ||
        !(snapshot = malloc((size_t)info.st_size + 1))) goto cleanup;
    size_t used = 0;
    while (used < (size_t)info.st_size) {
        size_t request = (size_t)info.st_size - used;
        ssize_t n = read(fd, snapshot + used, request > 1048576 ? 1048576 : request);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) goto cleanup;
        used += (size_t)n;
    }
    char extra;
    ssize_t trailing;
    do { trailing = read(fd, &extra, 1); } while (trailing < 0 && errno == EINTR);
    if (trailing != 0) goto cleanup;
    int closed = close(fd);
    fd = -1;
    if (closed) goto cleanup;
    /* Fold only the SDK's indented comma continuations. A list item
       consumes at least one opening bracket or comma in the snapshot. */
    size_t len = 0;
    for (size_t i = 0; i < used; ++i) {
        char c = snapshot[i];
        if (c == '\n') {
            while (len && snapshot[len-1] == ' ') --len;
            if (len && snapshot[len-1] == ',') {
                if (i + 1 >= used || snapshot[i+1] != ' ') goto cleanup;
                while (i + 1 < used && snapshot[i+1] == ' ') ++i;
                continue;
            }
        } else if (c < ' ' || c > '~') goto cleanup;
        if (c == '[' || c == ',') ++t->capacity;
        snapshot[len++] = c;
    }
    snapshot[len] = 0;
    t->cursor = snapshot;
    if (!t->capacity || t->capacity > SIZE_MAX / sizeof(*t->names) ||
        !(t->names = malloc(t->capacity * sizeof(*t->names)))) goto cleanup;
    *storage = snapshot;
    return 1;
cleanup:
    if (fd >= 0 && close(fd)) fputs("could not close SDK stub\n", stderr);
    free(snapshot);
    return 0;
}

/* One read of the SDK umbrella. No libSystem child path is ever opened. */
static inline int meo_macos_system_stub(const char *sdk, const char *source, MacSdkStub *out) {
    char path[PATH_MAX], resolved[PATH_MAX], *snapshot = NULL;
    MacSystemTapi t = {0};
    if (!sdk || !*sdk || !out) return 0;
    *out = (MacSdkStub){0};
    int length = snprintf(path, sizeof path, "%s/usr/lib/libSystem.tbd", sdk);
    /* Apple's unversioned alias normally names libSystem.B.tbd. Accept
       just the versioned file only if the alias itself does not exist.
       A dangling, escaping or malformed alias must fail in its own right. */
    struct stat info;
    if (length > 0 && (size_t)length < sizeof path && lstat(path, &info)) {
        if (errno != ENOENT) {
            fprintf(stderr, "%s: cannot inspect macOS system alias '%s' (SDK '%s'): %s\n",
                    source, path, sdk, strerror(errno));
            return 0;
        }
        length = snprintf(path, sizeof path, "%s/usr/lib/libSystem.B.tbd", sdk);
    }
    int ok = length > 0 && (size_t)length < sizeof path &&
             mac_tapi_path(sdk, path, resolved) && mac_read_tapi(resolved, &t, &snapshot) &&
             mac_tapi_project(&t, out);
    if (!ok)
        fprintf(stderr, "%s: cannot project compatible arm64 macOS system exports from '%s' (SDK '%s')\n",
                source, path, sdk);
    free(t.names);
    free(snapshot);
    return ok;
}
#endif
