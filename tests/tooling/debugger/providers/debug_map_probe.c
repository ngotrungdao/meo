#include "meo_debug_map.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int check(int condition, const char *message) {
    if (condition)
        return 1;
    fprintf(stderr, "debug map probe failed: %s\n", message);
    return 0;
}

static char *write_to_memory(const MeoDebugMap *map, size_t *length) {
    FILE *file = tmpfile();
    if (!file)
        return NULL;
    if (!meo_debug_map_write(map, file) || fflush(file) || fseek(file, 0, SEEK_END)) {
        fclose(file);
        return NULL;
    }
    long size = ftell(file);
    if (size < 0 || fseek(file, 0, SEEK_SET)) {
        fclose(file);
        return NULL;
    }
    char *text = malloc((size_t)size + 1);
    if (!text) {
        fclose(file);
        return NULL;
    }
    size_t read = fread(text, 1, (size_t)size, file);
    int close_failed = fclose(file) != 0;
    if (read != (size_t)size || close_failed) {
        free(text);
        return NULL;
    }
    text[size] = '\0';
    *length = (size_t)size;
    return text;
}

int main(void) {
    MeoDebugMap *map = meo_debug_map_create();
    if (!check(map != NULL, "create") ||
        !check(meo_debug_map_set_compiler(map, "meo", "test-1", 49), "compiler metadata") ||
        !check(meo_debug_map_set_source_root(map, ".", "relative-to-source-root"), "source root"))
        return 1;
    const char *path = "src/caf\u00e9 \"quoted\" file.meo\nline-two";
    uint32_t source = meo_debug_map_add_source(map, path, "utf-8");
    if (!check(source == 0, "first source") ||
        !check(meo_debug_map_add_source(map, "generated/support.c", "utf-8") == 1, "second source"))
        return 1;
    if (!check(meo_debug_map_add_source(map, NULL, "utf-8") == MEO_DEBUG_MAP_NO_ID,
               "missing source path") ||
        !check(meo_debug_map_add_source(map, "x", "") == MEO_DEBUG_MAP_NO_ID,
               "empty source encoding"))
        return 1;
    const char *arguments[] = {"int64", "string \"value\"", "\\path"};
    MeoDebugFunction add = {
        "add", "m0_probe.add", "meo_f_6d305f70726f62652e616464_2", 0, 10, 80, 0,
        NULL, 0, 0, NULL
    };
    MeoDebugFunction generic = {
        "identity<int64,string>", "m0_probe.identity<T>", "meo_f_6964656e74697479_7",
        0, 90, 130, 0, "identity<T>", 7, 3, arguments
    };
    if (!check(meo_debug_map_add_function(map, &add) == 0, "add function") ||
        !check(meo_debug_map_add_function(map, &generic) == 1, "generic function"))
        return 1;
    MeoDebugFunction invalid_function = generic;
    invalid_function.source_id = 2;
    if (!check(meo_debug_map_add_function(map, &invalid_function) == MEO_DEBUG_MAP_NO_ID,
               "invalid function source reference"))
        return 1;
    invalid_function = generic;
    invalid_function.generic_origin = NULL;
    if (!check(meo_debug_map_add_function(map, &invalid_function) == MEO_DEBUG_MAP_NO_ID,
               "generic without origin"))
        return 1;

    MeoDebugStatement statement = {0, 0, 20, 35, 0, 1, 4198, 4199};
    MeoDebugStatement synthetic = {0, 0, 40, 50, 1, 0, 0, 0};
    MeoDebugStatement generic_statement = {1, 0, 90, 100, 0, 1, 5000, 5002};
    if (!check(meo_debug_map_add_statement(map, &statement) == 0, "statement") ||
        !check(meo_debug_map_add_statement(map, &synthetic) == 1, "synthetic statement") ||
        !check(meo_debug_map_add_statement(map, &generic_statement) == 2, "generic statement"))
        return 1;
    MeoDebugStatement invalid_statement = statement;
    invalid_statement.function_id = 2;
    if (!check(meo_debug_map_add_statement(map, &invalid_statement) == MEO_DEBUG_MAP_NO_ID,
               "invalid statement function reference"))
        return 1;
    invalid_statement = statement;
    invalid_statement.has_generated = 1;
    invalid_statement.generated_begin_line = 0;
    if (!check(meo_debug_map_add_statement(map, &invalid_statement) == MEO_DEBUG_MAP_NO_ID,
               "invalid generated range"))
        return 1;

    MeoDebugLocal sum = {
        0, 0, "sumValue", "meo_v_73756d56616c7565", "int64", MEO_DEBUG_OWNERSHIP_VALUE, 0, 1, 20, 50
    };
    MeoDebugLocal parameter = {
        0, 0, "aValue", "meo_v_61", "int64", MEO_DEBUG_OWNERSHIP_BORROWED, 1, 0, 0, 0
    };
    MeoDebugLocal generic_local = {
        1, 0, "valueOwner", "meo_v_76616c75654f776e6572", "string", MEO_DEBUG_OWNERSHIP_STRONG, 1, 1, 90, 130
    };
    if (!check(meo_debug_map_add_local(map, &sum) == 0, "scope local") ||
        !check(meo_debug_map_add_local(map, &parameter) == 1, "parameter local") ||
        !check(meo_debug_map_add_local(map, &generic_local) == 2, "generic local"))
        return 1;
    invalid_statement.has_generated = 0;
    MeoDebugLocal invalid_local = sum;
    invalid_local.ownership = (MeoDebugOwnership)99;
    if (!check(meo_debug_map_add_local(map, &invalid_local) == MEO_DEBUG_MAP_NO_ID,
               "invalid ownership"))
        return 1;

    size_t length = 0;
    char *text = write_to_memory(map, &length);
    if (!check(text != NULL, "write first JSON"))
        return 1;
    size_t second_length = 0;
    char *second = write_to_memory(map, &second_length);
    if (!check(second != NULL && second_length == length && !memcmp(text, second, length),
               "deterministic JSON output"))
        return 1;
    free(second);
    if (!check(strstr(text, "\"format\": \"meo-debug-map\"") &&
               strstr(text, "\"version\": 1") &&
               strstr(text, "\"qualified_name\": \"m0_probe.add\"") &&
               strstr(text, "\"generic\": null") &&
               strstr(text, "\\\"quoted\\\"") &&
               strstr(text, "\"ownership\": \"borrowed\""),
               "JSON field content"))
        return 1;

    char error[256];
    MeoDebugMap *parsed = meo_debug_map_read(text, length, error, sizeof(error));
    if (!check(parsed != NULL, "read round trip")) {
        fprintf(stderr, "reader error: %s\n", error);
        return 1;
    }
    if (!check(meo_debug_map_source_count(parsed) == 2 &&
               meo_debug_map_function_count(parsed) == 2 &&
               meo_debug_map_statement_count(parsed) == 3 &&
               meo_debug_map_local_count(parsed) == 3, "round-trip counts") ||
        !check(!strcmp(meo_debug_map_compiler_name(parsed), "meo") &&
               !strcmp(meo_debug_map_compiler_version(parsed), "test-1") &&
               meo_debug_map_stdlib_revision(parsed) == 49 &&
               !strcmp(meo_debug_map_source_root(parsed), ".") &&
               !strcmp(meo_debug_map_source_root_convention(parsed), "relative-to-source-root"),
               "round-trip metadata") ||
        !check(!strcmp(meo_debug_map_sources(parsed)[0].path, path), "round-trip escaped source") ||
        !check(meo_debug_map_functions(parsed)[1].generic_argument_count == 3 &&
               !strcmp(meo_debug_map_functions(parsed)[1].generic_arguments[1], arguments[1]) &&
               !strcmp(meo_debug_map_functions(parsed)[1].generic_origin, "identity<T>") &&
               meo_debug_map_functions(parsed)[1].specialization_id == 7,
               "round-trip generic function") ||
        !check(meo_debug_map_statements(parsed)[0].has_generated &&
               meo_debug_map_statements(parsed)[0].generated_begin_line == 4198 &&
               meo_debug_map_statements(parsed)[0].generated_end_line == 4199 &&
               meo_debug_map_statements(parsed)[1].synthetic &&
               !meo_debug_map_statements(parsed)[1].has_generated,
               "round-trip statements") ||
        !check(meo_debug_map_locals(parsed)[0].has_scope &&
               meo_debug_map_locals(parsed)[0].scope_end == 50 &&
               meo_debug_map_locals(parsed)[0].ownership == MEO_DEBUG_OWNERSHIP_VALUE &&
               meo_debug_map_locals(parsed)[1].parameter &&
               !meo_debug_map_locals(parsed)[1].has_scope &&
               meo_debug_map_locals(parsed)[2].ownership == MEO_DEBUG_OWNERSHIP_STRONG,
               "round-trip locals"))
        return 1;
    meo_debug_map_destroy(parsed);
    char *corrupt = malloc(length + 1);
    if (!check(corrupt != NULL, "mutated map copy") || !corrupt)
        return 1;
    memcpy(corrupt, text, length + 1);
    char *field = strstr(corrupt, "\"source_id\": 0");
    char *digit = field ? strchr(field, '0') : NULL;
    if (!check(digit != NULL, "source reference field") || !digit)
        return 1;
    *digit = '9';
    if (!check(meo_debug_map_read(corrupt, length, error, sizeof(error)) == NULL,
               "invalid source reference rejected"))
        return 1;
    *digit = '0';
    field = strstr(corrupt, "\"ownership\": \"value\"");
    if (!check(field != NULL, "ownership field") || !field)
        return 1;
    char *ownership = strchr(field, ':') + 3;
    memcpy(ownership, "xxxxx", 5);
    if (!check(meo_debug_map_read(corrupt, length, error, sizeof(error)) == NULL,
               "invalid ownership rejected"))
        return 1;
    memcpy(ownership, "value", 5);
    field = strstr(corrupt, "\"version\": 1");
    if (!check(field != NULL, "version field") || !field)
        return 1;
    char *version = strchr(field, ':') + 2;
    *version = '2';
    if (!check(meo_debug_map_read(corrupt, length, error, sizeof(error)) == NULL,
               "unsupported version rejected"))
        return 1;
    *version = '1';
    if (!check(meo_debug_map_read(corrupt, length / 2, error, sizeof(error)) == NULL,
               "truncated contract rejected"))
        return 1;
    free(corrupt);
    free(text);

    if (!check(meo_debug_map_read("{", 1, error, sizeof(error)) == NULL && error[0],
               "truncated JSON rejected"))
        return 1;
    meo_debug_map_destroy(map);
    puts("PASS debug-map contract");
    return 0;
}
