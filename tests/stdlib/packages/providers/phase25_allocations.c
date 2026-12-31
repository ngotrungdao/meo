/* Isolate template allocation faults. Real project tests cover name validation. */
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "compiler.h"

static int attempts, fail_at, live;

static void *counted_malloc(size_t bytes) {
    if (++attempts == fail_at) return NULL;
    void *p = malloc(bytes);
    if (p) ++live;
    return p;
}

static void counted_free(void *p) {
    if (p) --live;
    free(p);
}

int meo_valid_module_name(const char *name) {
    return name && !strcmp(name, "sample");
}

#define malloc counted_malloc
#define free counted_free
#include "../../../../driver/common/commands/cli_commands.c"
#undef free
#undef malloc

static int probe(const char *path, int mode) {
    (void)mode;
    return strcmp(path, "stdlib/providers.toml") != 0;
}

int main(void) {
    assert(meo_cli_info(2, "doctor", "", probe) == 1);
    for (int library = 0; library <= 1; ++library) {
        int count = library ? MEO_CLI_TEMPLATE_COUNT : MEO_CLI_EXAMPLE_DIR;
        int total = 0;
        for (fail_at = 0; fail_at <= total; ++fail_at) {
            char *files[MEO_CLI_TEMPLATE_COUNT] = {0};
            attempts = 0;
            for (int i = 0; i < count; ++i) {
                if (meo_cli_directory(i)) continue;
                files[i] = meo_cli_template_file(i, "sample", library);
                if (!files[i]) {
                    assert(fail_at && attempts == fail_at);
                    break;
                }
                assert(*files[i]);
            }
            if (!fail_at) total = attempts;
            else assert(attempts == fail_at);
            for (int i = count - 1; i >= 0; --i) counted_free(files[i]);
            assert(live == 0);
        }
        assert(total == (library ? 7 : 4));
    }
    puts("PASS templates, 11 allocation failures, zero live allocations");
    return 0;
}
