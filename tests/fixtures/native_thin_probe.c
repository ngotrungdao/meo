/* Run beside add.o and unused.o with the GNU thin archive as argv[1].
   Both inputs are arm64 macOS objects. The probe itself runs on any host. */
#include "native/macho64/native_macho_archive.h"
#include "native/archive/archive_plan.h"
#include "archive_test_stage.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    unsigned add, unused, reads, fail_at;
} Capture;

static unsigned char *read_file(const char *path, size_t *size) {
    FILE *file = fopen(path, "rb");
    unsigned char *bytes = NULL;
    long length = 0;
    int ok = file && !fseek(file, 0, SEEK_END) && (length = ftell(file)) > 0 &&
             !fseek(file, 0, SEEK_SET) && (bytes = malloc((size_t)length)) &&
             fread(bytes, 1, (size_t)length, file) == (size_t)length;
    if (file && fclose(file))
        ok = 0;
    if (!ok) {
        free(bytes);
        return NULL;
    }
    *size = (size_t)length;
    return bytes;
}

static int capture(void *context, const char *path, size_t expected, size_t budget,
                   unsigned char **owned, size_t *out_size) {
    if (!expected || expected > budget) return 0;
    *out_size = expected;
    Capture *state = context;
    size_t size;
    if (!strcmp(path, "add.o"))
        ++state->add;
    else if (!strcmp(path, "unused.o"))
        ++state->unused;
    else
        return 0;
    *owned = read_file(path, &size);
    /* Fail with a non-null buffer so a leak checker can verify rollback. */
    return *owned && size == expected && ++state->reads != state->fail_at;
}

static int check_packed(const unsigned char *data, size_t size, unsigned cpu) {
    NativeSymbol unused = {.name = "unused"}, add = {.name = "add", .next = &unused};
    size_t members = 0;
    if (!data || size < 8 || memcmp(data, "!<arch>\n", 8))
        return 0;
    for (size_t i = 0; i < size; ++i)
        if ((size - i >= 5 && !memcmp(data + i, "add.o", 5)) ||
            (size - i >= 8 && !memcmp(data + i, "unused.o", 8)))
            return 0;
    return native_macho_named_archive_count(data, size, cpu, &members) && members == 2 &&
           native_inspect_macho_archive(data, size, cpu, &add) &&
           add.local_definitions == 1 && unused.local_definitions == 1;
}

static int check_case(const unsigned char *data, size_t size, unsigned fail_at, int success) {
    const unsigned cpu = 0x0100000cu;
    Capture state = {.fail_at = fail_at};
    TestArchive file = {0};
    ArStage stage = {&file, test_append, test_finish, NULL, 0};
    int result = ar_normalize((ArBytes){data, size}, 1, &state, capture,
                              native_check_macho_expanded, &stage);
    int ok = success ? result && state.add == 1 && state.unused == 1 && state.reads == 2 &&
                       stage.view && check_packed(stage.view, stage.size, cpu)
                     : !result && !stage.view && !stage.size && state.reads == fail_at &&
                       state.add + state.unused == fail_at;
    if (!ok)
        fprintf(stderr, "thin probe failed at size %zu, failure step %u, reads %u\n",
                size, fail_at, state.reads);
    return ok;
}

int main(int argc, char **argv) {
    size_t size;
    unsigned char *data = argc == 2 ? read_file(argv[1], &size) : NULL;
    if (!data)
        return 2;
    int ok = check_case(data, size, 0, 1);
    for (size_t n = 0; ok && n < size; ++n) {
        /* Give ASan an allocation boundary at every truncated length. */
        unsigned char *prefix = malloc(n ? n : 1);
        if (prefix)
            memcpy(prefix, data, n);
        ok = prefix && check_case(prefix, n, 0, 0);
        free(prefix);
    }
    ok = ok && check_case(data, size, 1, 0) && check_case(data, size, 2, 0) &&
         check_case(data, size, 0, 1);
    free(data);
    if (ok)
        printf("PASS thin archive, %zu truncations, two capture failures and repair\n", size);
    return ok ? 0 : 1;
}
