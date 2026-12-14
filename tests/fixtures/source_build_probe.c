#include "common/source_build.h"
#include <stdio.h>
#include <string.h>

static char events[4];
static int event_count, generate_ok, save_ok, link_ok, expect_main, arguments_ok;
static int module_context, native_context, output_context;
static const Vo4Source input = {"input.vo4", "void main() {}"};

static int load_module(void *context, const char *name, const Vo4Source **sources, size_t *count) {
    (void)context;
    (void)name;
    (void)sources;
    (void)count;
    return 0;
}

static int validate_native(void *context, FILE *generated, FILE *declarations, FILE *symbols) {
    (void)context;
    (void)generated;
    (void)declarations;
    (void)symbols;
    return 1;
}

int vo4_generate_native_project_with_options(const Vo4Source *sources, size_t count, FILE *output,
        int require_main, Vo4LoadModule load, void *context, FILE *declarations, FILE *symbols,
        Vo4ValidateNative validate, void *validation_context, unsigned disabled_features) {
    events[event_count++] = 'G';
    arguments_ok = sources == &input && count == 1 && output == stdout &&
                   require_main == expect_main && load == load_module && context == &module_context &&
                   declarations == stdout && symbols == stdout && validate == validate_native &&
                   validation_context == &native_context && disabled_features == VO4_DISABLE_WEAK_SETS;
    return generate_ok;
}

static int save_generated(void *context, FILE *generated) {
    events[event_count++] = 'S';
    arguments_ok = arguments_ok && context == &output_context && generated == stdout;
    return save_ok;
}

static int build_executable(void *context) {
    events[event_count++] = 'L';
    arguments_ok = arguments_ok && context == &output_context;
    return link_ok;
}

static int check_case(int generates, int saves, int links, int emit_only,
                      int expected_result, const char *expected_events) {
    generate_ok = generates;
    save_ok = saves;
    link_ok = links;
    expect_main = !emit_only;
    arguments_ok = 0;
    event_count = 0;
    memset(events, 0, sizeof(events));
    Vo4SourceBuild build = {&input, 1, stdout, stdout, stdout, emit_only, VO4_DISABLE_WEAK_SETS,
                            load_module, &module_context, validate_native, &native_context,
                            save_generated, build_executable, &output_context};
    int result = driver_run_source_build(&build);
    return result == expected_result && arguments_ok && !strcmp(events, expected_events);
}

int main(void) {
    if (!check_case(0, 1, 1, 0, 0, "G") ||
        !check_case(1, 0, 1, 0, 0, "GS") ||
        !check_case(1, 1, 0, 0, 0, "GSL") ||
        !check_case(1, 1, 1, 1, 1, "GS") ||
        !check_case(1, 1, 1, 0, 1, "GSL")) {
        fputs("source build coordination probe failed\n", stderr);
        return 1;
    }
    return 0;
}
