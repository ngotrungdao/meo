#ifndef __APPLE__
#define _XOPEN_SOURCE 700
#else
#define _DARWIN_C_SOURCE 1
#endif
#include "test_command.h"
#include "test_process.h"
#include "../common/cli_options.h"
#include "../common/json.h"
#include "../analysis/analysis_project.h"
#include "../analysis/analysis_service.h"
#include "../common/package_build_internal.h"
#ifdef _WIN32
#include "../host/windows/project_commands.h"
#include <windows.h>
#else
#ifdef __APPLE__
#include "../host/macos/package_macos.h"
#else
#include "../host/linux/package_linux.h"
#endif
#include <unistd.h>
#endif
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void test_usage(FILE *stream) {
    fputs("usage: meo test [path] [--list] [--json] [--module name | --test module::test_name]\n", stream);
}

static int build_test_sources(const MeoPackageBuildOverride *override) {
#ifdef _WIN32
    return meo_windows_test_build(override);
#elif defined(__APPLE__)
    return meo_macos_test_build(override);
#else
    return meo_linux_test_build(override);
#endif
}

static PackagePath *parent_path(const PackagePath *path) {
#ifdef _WIN32
    const wchar_t *last = NULL;
    for (const wchar_t *cursor = path; *cursor; ++cursor)
        if (*cursor == L'\\' || *cursor == L'/')
            last = cursor;
    if (!last)
        return NULL;
    size_t length = (size_t)(last - path) + 1;
    if (length == 1 && path[0] != L'\\')
        return NULL;
    wchar_t *parent = malloc((length + 1) * sizeof(*parent));
    if (parent) {
        memcpy(parent, path, length * sizeof(*parent));
        parent[length] = 0;
    }
    return parent;
#else
    const char *last = strrchr(path, '/');
    if (!last)
        return NULL;
    size_t length = (size_t)(last - path) + 1;
    char *parent = malloc(length + 1);
    if (parent) {
        memcpy(parent, path, length);
        parent[length] = 0;
    }
    return parent;
#endif
}

static PackagePath *find_project_root(const PackagePath *start) {
    PackagePath *directory = package_canonical(start, 1);
    if (!directory)
        return NULL;
    for (;;) {
        PackagePath *manifest_path = package_join_utf8(directory, "meo.toml");
        PackagePath *manifest = manifest_path ? package_canonical(manifest_path, 0) : NULL;
        free(manifest_path);
        if (manifest) {
            free(manifest);
            return directory;
        }
        PackagePath *parent = package_join_utf8(directory, "..");
        PackagePath *up = parent ? package_canonical(parent, 1) : NULL;
        free(parent);
        if (!up || package_path_equal(directory, up)) {
            free(up);
            free(directory);
            return NULL;
        }
        free(directory);
        directory = up;
    }
}

static void print_diagnostics(const MeoAnalysisResult *result) {
    for (size_t i = 0; i < result->diagnostic_count && i < 16; ++i) {
        const MeoAnalysisDiagnostic *diagnostic = &result->diagnostics[i];
        fprintf(stderr, "%s:%d: %s\n", diagnostic->primary.path,
                diagnostic->legacy_line, diagnostic->message);
    }
}

static int append_format(char **buffer, size_t *length, size_t *capacity,
                         const char *format, ...) {
    va_list arguments;
    va_start(arguments, format);
    int required = vsnprintf(NULL, 0, format, arguments);
    va_end(arguments);
    if (required < 0 || (size_t)required > SIZE_MAX - *length - 1)
        return 0;
    size_t needed = *length + (size_t)required + 1;
    if (needed > *capacity) {
        size_t grown = *capacity ? *capacity : 256;
        while (grown < needed && grown <= SIZE_MAX / 2)
            grown *= 2;
        if (grown < needed)
            grown = needed;
        char *replacement = realloc(*buffer, grown);
        if (!replacement)
            return 0;
        *buffer = replacement;
        *capacity = grown;
    }
    va_start(arguments, format);
    int written = vsnprintf(*buffer + *length, *capacity - *length, format, arguments);
    va_end(arguments);
    if (written != required)
        return 0;
    *length += (size_t)written;
    return 1;
}

static int name_in_sources(const char *name, const MeoSource *sources, size_t count) {
    for (size_t i = 0; i < count; ++i)
        if (sources[i].path && !strcmp(name, sources[i].path))
            return 1;
    return 0;
}


typedef struct {
    const char *path, *module, *function;
    int list, json, overlays, cancellable, cancelled, write_error;
    char **debug_name;
} TestOptions;

static int put(MeoJson *object, const char *key, MeoJson *value) {
    if (value && meo_json_set(object, key, value))
        return 1;
    meo_json_free(value);
    return 0;
}

/* Only the driver writes JSON. Never parse test output as a result. */
static int event(TestOptions *options, const char *kind, const char *module,
                 const MeoAnalysisSymbol *test, const char *status, const char *root) {
    if (!options->json)
        return 1;
    if (options->write_error)
        return 0;
    MeoJson *row = meo_json_new_object();
    char *text = NULL;
    size_t length = 0;
    int ok = row && put(row, "version", meo_json_new_number_unsigned(1)) &&
        put(row, "event", meo_json_new_string(kind)) &&
        (!root || put(row, "project", meo_json_new_string(root))) &&
        (!module || put(row, "module", meo_json_new_string(module))) &&
        (!status || put(row, "status", meo_json_new_string(status))) &&
        (!test || (put(row, "name", meo_json_new_string(test->name)) &&
                   put(row, "path", meo_json_new_string(test->path)) &&
                   put(row, "begin", meo_json_new_number_unsigned(test->begin)) &&
                   put(row, "end", meo_json_new_number_unsigned(test->end)))) &&
        meo_json_serialize(row, &text, &length) &&
        fwrite(text, 1, length, stdout) == length && fputc('\n', stdout) != EOF &&
        !fflush(stdout);
    free(text);
    meo_json_free(row);
    if (!ok) {
        fputs("meo test: cannot write test event\n", stderr);
        options->write_error = 1;
    }
    return ok;
}

static int read_overlays(MeoAnalysisService *service) {
    char *buffer = NULL, error[256] = {0};
    size_t length = 0, capacity = 0;
    int ok = 0;
    MeoJson *items = NULL;
    for (;;) {
        if (length == capacity) {
            if (capacity > SIZE_MAX / 2)
                goto done;
            size_t next = capacity ? capacity * 2 : 4096;
            char *grown = realloc(buffer, next);
            if (!grown)
                goto done;
            capacity = next;
            buffer = grown;
        }
        size_t got = fread(buffer + length, 1, capacity - length, stdin);
        if (!got)
            break;
        length += got;
    }
    if (ferror(stdin))
        goto done;
    items = meo_json_parse(buffer, length, error, sizeof(error));
    if (!items || items->kind != MEO_JSON_ARRAY)
        goto done;
    for (size_t i = 0; i < items->u.array.count; ++i) {
        MeoJson *item = items->u.array.items[i];
        MeoJson *path = meo_json_member(item, "path"), *text = meo_json_member(item, "text");
        if (!path || path->kind != MEO_JSON_STRING || !text || text->kind != MEO_JSON_STRING)
            goto done;
        PackagePath *input = package_path_from_utf8(path->u.text);
        PackagePath *canonical = input ? package_canonical(input, 0) : NULL;
        char *source = canonical ? package_path_to_utf8(canonical) : NULL;
        int applied = source && meo_analysis_service_override_source(service, source, text->u.text);
        free(input);
        free(canonical);
        free(source);
        if (!applied)
            goto done;
    }
    ok = 1;
done:
    if (!ok)
        fprintf(stderr, "meo test: cannot load discovery overlays %s\n", error);
    meo_json_free(items);
    free(buffer);
    return ok;
}

static int compare_tests(const void *left, const void *right) {
    const MeoAnalysisSymbol *a = *(const MeoAnalysisSymbol *const *)left;
    const MeoAnalysisSymbol *b = *(const MeoAnalysisSymbol *const *)right;
    return strcmp(a->name, b->name);
}

static int stopped(TestOptions *options) {
    if (options->cancellable && meo_test_cancel_requested())
        options->cancelled = 1;
    return options->cancelled || options->write_error;
}

static int execute(TestOptions *options, const char *executable, const char *module,
                   const MeoAnalysisSymbol **tests, size_t count) {
    if (!options->json)
        return meo_test_run(executable, NULL, 0, &options->cancelled) == 0;
    int ok = 1, skip = 0;
    for (size_t i = 0; i < count && !options->write_error; ++i) {
        const char *result = "skipped";
        if (!skip && !stopped(options)) {
            char index[32];
            snprintf(index, sizeof(index), "%zu", i);
            if (!event(options, "started", module, tests[i], NULL, NULL))
                return 0;
            int code = meo_test_run(executable, index, options->cancellable, &options->cancelled);
            if (options->cancelled)
                result = "cancelled";
            else if (code == 0)
                result = "passed";
            else if (code == 97)
                result = "failed";
            else {
                result = code < 0 ? "error" : "crashed";
                fprintf(stderr, "meo test: %s::%s exited with status %d\n",
                        module, tests[i]->name, code);
                skip = 1;
            }
        }
        if (strcmp(result, "passed"))
            ok = 0;
        event(options, "result", module, tests[i], result, NULL);
    }
    return ok && !options->write_error;
}

/* The snapshot owns the selected symbols. Release it after the synchronous
   build, before advancing to the next module. */
static int test_module(TestOptions *options, const char *root, MeoAnalysisProject *project,
                       MeoAnalysisService *service, const char *module,
                       const MeoSource *files, size_t file_count) {
    int ok = 0;
    const char *status = "error";
    char error[256] = {0};
    MeoAnalysisSnapshot *snapshot = NULL, *checked = NULL;
    const MeoAnalysisSymbol **tests = NULL;
    char *runner = NULL, *runner_path = NULL, *entry = NULL, *output = NULL, *executable = NULL;
    size_t length = 0, capacity = 0, count = 0;
    if (!files || !file_count ||
        !meo_analysis_module_entry(service, project, module, &snapshot, error, sizeof(error))) {
        fprintf(stderr, "meo test: %s: %s\n", module, *error ? error : "cannot load test module");
        goto done;
    }
    const MeoAnalysisResult *result = meo_analysis_snapshot_result(snapshot);
    print_diagnostics(result);
    if (!result->success)
        goto done;
    if (result->symbol_count && !(tests = calloc(result->symbol_count, sizeof(*tests))))
        goto allocation;
    for (size_t i = 0; i < result->symbol_count; ++i) {
        const MeoAnalysisSymbol *symbol = &result->symbols[i];
        if (strncmp(symbol->name, "test_", 5) || strcmp(symbol->kind, "function") ||
            (symbol->owner && symbol->owner[0]) || !name_in_sources(symbol->path, files, file_count) ||
            (options->function && strcmp(options->function, symbol->name)))
            continue;
        if (strcmp(symbol->type, "bool")) {
            fprintf(stderr, "%s:%zu: meo test: test function '%s' must return bool\n",
                    symbol->path, symbol->line, symbol->name);
            goto done;
        }
        tests[count++] = symbol;
    }
    if (!count) {
        if (options->function)
            fprintf(stderr, "meo test: unknown test %s::%s\n", module, options->function);
        else
            fprintf(stderr, "meo test: %s: no test_* functions returning bool found\n", module);
        goto done;
    }
    qsort(tests, count, sizeof(*tests), compare_tests);
    size_t unique = 0;
    for (size_t i = 0; i < count; ++i)
        if (!unique || strcmp(tests[i]->name, tests[unique - 1]->name))
            tests[unique++] = tests[i];
    count = unique;
    int machine = options->json && !options->list;
    if (!append_format(&runner, &length, &capacity,
            "module %s;\n\nimport std.console as __meo_test_console;\n"
            "import std.process as __meo_test_process;\n\nvoid main() {\n", module))
        goto allocation;
    if (machine && !append_format(&runner, &length, &capacity,
            "    string v_index = __meo_test_process.argumentAt(0) ?? \"\";\n"))
        goto allocation;
    for (size_t i = 0; i < count; ++i) {
        const char *name = tests[i]->name;
        if (machine) {
            if (!append_format(&runner, &length, &capacity,
                    "    if (v_index == \"%zu\") {\n"
                    "        if (!%s()) { __meo_test_process.setExitCode(97); }\n"
                    "        return;\n    }\n", i, name))
                goto allocation;
        } else if (!append_format(&runner, &length, &capacity,
                "    if (%s()) {\n"
                "        __meo_test_console.print(\"PASS %s::%s\");\n"
                "    } else {\n"
                "        __meo_test_console.print(\"FAIL %s::%s\");\n"
                "        __meo_test_process.setExitCode(%d);\n"
                "    }\n", name, module, name, module, name, options->debug_name ? 97 : 1))
            goto allocation;
    }
    if (!append_format(&runner, &length, &capacity,
            machine ? "    __meo_test_process.setExitCode(98);\n}\n" : "}\n"))
        goto allocation;
    runner_path = meo_analysis_test_runner_path(files[0].path);
    if (!runner_path)
        goto allocation;
    if (name_in_sources(runner_path, files, file_count)) {
        fprintf(stderr, "meo test: generated entry conflicts with %s\n", runner_path);
        goto done;
    }
    MeoSource extra = {runner_path, runner};
    if (options->list) {
        /* Validate actual no-argument calls, including generic/overload
           resolution, without invoking code generation or linking. */
        MeoSource *sources = calloc(file_count + 1, sizeof(*sources));
        if (!sources)
            goto allocation;
        memcpy(sources, files, file_count * sizeof(*sources));
        sources[file_count] = extra;
        int analyzed = meo_analysis_project_analyze_sources(service, project, sources,
            file_count + 1, &checked, error, sizeof(error), 1);
        free(sources);
        if (!analyzed) {
            fprintf(stderr, "meo test: %s: %s\n", module, error);
            goto done;
        }
        result = meo_analysis_snapshot_result(checked);
        print_diagnostics(result);
        if (!result->success)
            goto done;
        for (size_t i = 0; i < count; ++i) {
            if (options->json)
                event(options, "test", module, tests[i], NULL, NULL);
            else
                printf("%s::%s\n", module, tests[i]->name);
        }
        ok = !options->write_error;
        goto done;
    }
    const char *leaf = strrchr(files[0].path, '/');
    const char *backslash = strrchr(files[0].path, '\\');
    if (backslash && (!leaf || backslash > leaf))
        leaf = backslash;
    leaf = leaf ? leaf + 1 : files[0].path;
    size_t entry_size = strlen(module) + strlen(leaf) + sizeof("src//");
    size_t output_size = strlen(module) + sizeof("__meo_test_");
    entry = malloc(entry_size);
    output = malloc(output_size);
    if (!entry || !output)
        goto allocation;
    snprintf(entry, entry_size, "src/%s/%s", module, leaf);
    const char *prefix = !strncmp(meo_analysis_application_name(project), "__", 2)
        ? "_meo_test_" : "__meo_test_";
    snprintf(output, output_size, "%s%s", prefix, module);
    MeoPackageBuildOverride override = {
        entry, &extra, 1, output, 1,
        options->debug_name ? MEO_BUILD_PROFILE_DEBUG : MEO_BUILD_PROFILE_NORMAL
    };
    if (stopped(options) || build_test_sources(&override))
        goto done;
    if (options->debug_name) {
        *options->debug_name = output;
        output = NULL;
        ok = 1;
        goto done;
    }
#ifdef _WIN32
    const char *suffix = ".exe";
#else
    const char *suffix = "";
#endif
    size_t size = strlen(root) + sizeof("/build/") + strlen(output) + strlen(suffix);
    executable = malloc(size);
    if (!executable)
        goto allocation;
    snprintf(executable, size, "%s/build/%s%s", root, output, suffix);
    ok = execute(options, executable, module, tests, count);
    status = "failed";
    goto done;
allocation:
    fputs("meo test: cannot allocate runner data\n", stderr);
done:
    if (!ok && !options->list && !strcmp(status, "error"))
        for (size_t i = 0; i < count; ++i)
            event(options, "result", module, tests[i], "skipped", NULL);
    event(options, "module", module, NULL, options->cancelled ? "cancelled" :
          ok ? (options->list ? "listed" : "passed") : status, NULL);
    if (!options->json && !options->list && !options->debug_name)
        printf("%s %s\n", ok ? "PASS" : "FAIL", module);
    free(executable);
    free(output);
    free(entry);
    free(runner_path);
    free(runner);
    free(tests);
    meo_analysis_snapshot_destroy(checked);
    meo_analysis_snapshot_destroy(snapshot);
    return ok;
}

static int test_utf8(TestOptions *options) {
    const char *path = options->path;
    PackagePath *argument = path ? package_path_from_utf8(path) : NULL;
    if (path && !argument)
        return 1;
    PackagePath *directory = argument ? package_canonical(argument, 1) : NULL;
    PackagePath *file = NULL;
    if (argument && !directory)
        file = package_canonical(argument, 0);
    if (!path) {
        PackagePath *cwd_path = package_path_from_utf8(".");
        directory = cwd_path ? package_canonical(cwd_path, 1) : NULL;
        free(cwd_path);
    }
    if (!directory && !file) {
        fprintf(stderr, "meo test: cannot access path '%s'\n",
                path ? path : ".");
        free(argument);
        return 1;
    }
    PackagePath *start = directory;
    PackagePath *file_parent = NULL;
    if (!start && file) {
        file_parent = parent_path(file);
        start = file_parent;
    }
    PackagePath *root = start ? find_project_root(start) : NULL;
    int status = 1;
    if (!root) {
        fputs("meo test: cannot find meo.toml in this directory or its parents\n", stderr);
        goto done;
    }
    char *root_utf8 = package_path_to_utf8(root);
    if (!root_utf8) {
        fputs("meo test: cannot represent project path\n", stderr);
        goto done;
    }
    char error[256] = {0};
    MeoAnalysisService *service = meo_analysis_service_create();
    MeoAnalysisProject *project = meo_analysis_project_open(root_utf8, error, sizeof(error));
    if (!service || !project) {
        if (error[0])
            fprintf(stderr, "meo test: %s\n", error);
        else
            fputs("meo test: cannot open project analysis\n", stderr);
        meo_analysis_project_destroy(project);
        meo_analysis_service_destroy(service);
        free(root_utf8);
        goto done;
    }
#ifdef _WIN32
    wchar_t old_directory[32768];
    wchar_t *root_wide = package_wide(root_utf8);
    if (!GetCurrentDirectoryW(32768, old_directory) || !root_wide ||
        !SetCurrentDirectoryW(root_wide)) {
        fputs("meo test: cannot enter project directory\n", stderr);
        free(root_wide);
        meo_analysis_project_destroy(project);
        meo_analysis_service_destroy(service);
        free(root_utf8);
        goto done;
    }
#else
    char *old_directory = getcwd(NULL, 0);
    if (!old_directory || chdir(root_utf8)) {
        fputs("meo test: cannot enter project directory\n", stderr);
        free(old_directory);
        meo_analysis_project_destroy(project);
        meo_analysis_service_destroy(service);
        free(root_utf8);
        goto done;
    }
#endif
    size_t passed = 0, failed = 0;
    const char *module = NULL;
    const MeoSource *files = NULL;
    size_t file_count = 0;
    if (!event(options, "project", NULL, NULL, NULL, root_utf8))
        goto restore;
    if (!meo_analysis_application_name(project)) {
        fputs("meo test requires an application package\n", stderr);
        goto restore;
    }
    if (options->overlays && !read_overlays(service))
        goto restore;
    while (!stopped(options) &&
           (module = meo_analysis_next_test(project, module, options->module, &files, &file_count))) {
        if (options->module && strcmp(options->module, module))
            continue;
        if (test_module(options, root_utf8, project, service, module, files, file_count))
            ++passed;
        else
            ++failed;
        if (options->module)
            break;
    }
    if (!options->json && !options->list && !options->debug_name)
        printf("meo test: %zu passed, %zu failed\n", passed, failed);
    if (!passed && !failed && !stopped(options)) {
        if (options->module)
            fprintf(stderr, "meo test: unknown test module '%s'\n", options->module);
        else if (!options->list)
            fputs("meo test: no tests found under src/*_test/\n", stderr);
        failed = options->module || !options->list;
    }
    status = failed || stopped(options);
restore:
#ifdef _WIN32
    if (!SetCurrentDirectoryW(old_directory))
        status = 1;
    free(root_wide);
#else
    if (chdir(old_directory))
        status = 1;
    free(old_directory);
#endif
    meo_analysis_project_destroy(project);
    meo_analysis_service_destroy(service);
    free(root_utf8);
done:
    free(root);
    free(file_parent);
    free(directory);
    free(file);
    free(argument);
    return status;
}

static int select_test(TestOptions *options, char *selector) {
    char *separator = strstr(selector, "::");
    if (!separator || separator == selector || strncmp(separator + 2, "test_", 5) ||
        strchr(separator + 2, ':'))
        return 0;
    *separator = '\0';
    options->module = selector;
    options->function = separator + 2;
    return 1;
}

int meo_test_debug_build(const char *selector, char **name) {
    TestOptions options = {.debug_name = name};
    char *copy = strdup(selector);
    int status = 1;
    if (!copy || !select_test(&options, copy))
        fputs("meo debug: expected --test module::test_name\n", stderr);
    else
        status = test_utf8(&options);
    free(copy);
    return status;
}

static int command(int argc, char **argv) {
    TestOptions options = {0};
    for (int i = 2; i < argc; ++i) {
        if (i == 2 && (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h"))) {
            test_usage(stdout);
            return 0;
        }
        MeoCliOption option = meo_cli_option_utf8(argv[i]);
        if (option == MEO_CLI_OPTION_LIST && !options.list)
            options.list = 1;
        else if (option == MEO_CLI_OPTION_JSON && !options.json)
            options.json = 1;
        else if (option == MEO_CLI_OPTION_OVERLAYS && !options.overlays)
            options.overlays = 1;
        else if (option == MEO_CLI_OPTION_CANCEL_STDIN && !options.cancellable)
            options.cancellable = 1;
        else if (option == MEO_CLI_OPTION_MODULE && !options.module &&
                 i + 1 < argc && argv[i+1][0] && argv[i+1][0] != '-')
            options.module = argv[++i];
        else if (option == MEO_CLI_OPTION_TEST && !options.module &&
                 i + 1 < argc && argv[i+1][0] != '-' && select_test(&options, argv[i+1]))
            ++i;
        else if (!options.path && argv[i][0] != '-')
            options.path = argv[i];
        else
            goto invalid;
    }
    if ((options.overlays && (!options.list || !options.json)) ||
        (options.cancellable && (options.list || !options.json)))
        goto invalid;
    int status = test_utf8(&options);
    event(&options, "complete", NULL, NULL, options.cancelled ? "cancelled" :
          status ? "failed" : "ok", NULL);
    return status || options.write_error;
invalid:
    test_usage(stderr);
    return 2;
}

#ifdef _WIN32
int meo_test_command_wide(int argc, wchar_t **argv) {
    char **args = calloc((size_t)argc, sizeof(*args));
    if (!args)
        return 1;
    int count = 2;
    while (count < argc && (args[count] = package_utf8(argv[count])))
        ++count;
    int status = count == argc ? command(argc, args) : 1;
    for (int i = 2; i < count; ++i)
        free(args[i]);
    free(args);
    return status;
}
#else
int meo_test_command(int argc, char **argv) {
    return command(argc, argv);
}
#endif
