#ifndef __APPLE__
#define _XOPEN_SOURCE 700
#else
#define _DARWIN_C_SOURCE 1
#endif
#include "test_command.h"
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
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void test_usage(FILE *stream) {
    fputs("usage: meo test [path]\n", stream);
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

static int has_suffix(const char *text, const char *suffix) {
    size_t length = strlen(text), suffix_length = strlen(suffix);
    return length >= suffix_length && !strcmp(text + length - suffix_length, suffix);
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

static int compare_names(const void *left, const void *right) {
    return strcmp(*(const char *const *)left, *(const char *const *)right);
}

static int name_in_sources(const char *name, const MeoSource *sources, size_t count) {
    for (size_t i = 0; i < count; ++i)
        if (sources[i].path && !strcmp(name, sources[i].path))
            return 1;
    return 0;
}

static char *runner_path_for(const char *source_path) {
    const char *slash = strrchr(source_path, '/');
    const char *backslash = strrchr(source_path, '\\');
    const char *separator = slash;
    if (backslash && (!separator || backslash > separator))
        separator = backslash;
    size_t prefix = separator ? (size_t)(separator - source_path) + 1 : 0;
    static const char leaf[] = "__meo_test_runner.meo";
    char *path = malloc(prefix + sizeof(leaf));
    if (!path)
        return NULL;
    memcpy(path, source_path, prefix);
    memcpy(path + prefix, leaf, sizeof(leaf));
    return path;
}

static int run_test_executable(const char *path) {
#ifdef _WIN32
    wchar_t *wide = package_wide(path);
    if (!wide) {
        fputs("meo test: cannot represent test executable path\n", stderr);
        return -1;
    }
    size_t length = wcslen(wide);
    wchar_t *command = malloc((length + 3) * sizeof(*command));
    if (!command) {
        free(wide);
        fputs("meo test: cannot allocate test command line\n", stderr);
        return -1;
    }
    command[0] = L'"';
    wmemcpy(command + 1, wide, length);
    command[length + 1] = L'"';
    command[length + 2] = 0;
    STARTUPINFOW startup = {0};
    PROCESS_INFORMATION child = {0};
    startup.cb = sizeof(startup);
    BOOL launched = CreateProcessW(wide, command, NULL, NULL, TRUE, 0, NULL, NULL,
                                   &startup, &child);
    DWORD error = GetLastError();
    free(command);
    free(wide);
    if (!launched) {
        fprintf(stderr, "meo test: cannot start test executable '%s' (Windows error %lu)\n",
                path, error);
        return -1;
    }
    WaitForSingleObject(child.hProcess, INFINITE);
    DWORD exit_code = 1;
    if (!GetExitCodeProcess(child.hProcess, &exit_code))
        exit_code = 1;
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    return (int)exit_code;
#else
    pid_t child = fork();
    if (child < 0) {
        fprintf(stderr, "meo test: cannot start test executable: %s\n", strerror(errno));
        return -1;
    }
    if (!child) {
        char *arguments[2] = {(char *)path, NULL};
        execv(path, arguments);
        fprintf(stderr, "meo test: cannot execute '%s': %s\n", path, strerror(errno));
        _exit(127);
    }
    int child_status = 0;
    while (waitpid(child, &child_status, 0) < 0) {
        if (errno == EINTR)
            continue;
        fprintf(stderr, "meo test: cannot wait for test executable: %s\n", strerror(errno));
        return -1;
    }
    if (WIFEXITED(child_status))
        return WEXITSTATUS(child_status);
    if (WIFSIGNALED(child_status))
        return 128 + WTERMSIG(child_status);
    return -1;
#endif
}

static int test_utf8(const char *path, const char *cwd) {
    PackagePath *argument = path ? package_path_from_utf8(path) : NULL;
    if (path && !argument)
        return 1;
    PackagePath *directory = argument ? package_canonical(argument, 1) : NULL;
    PackagePath *file = NULL;
    if (argument && !directory)
        file = package_canonical(argument, 0);
    if (!path && cwd) {
        PackagePath *cwd_path = package_path_from_utf8(cwd);
        directory = cwd_path ? package_canonical(cwd_path, 1) : NULL;
        free(cwd_path);
    }
    if (!directory && !file) {
        fprintf(stderr, "meo test: cannot access path '%s'\n",
                path ? path : (cwd ? cwd : ""));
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
    PackagePath *tests_path = package_join_utf8(root, "src");
    PackagePath *tests_root = tests_path ? package_canonical(tests_path, 1) : NULL;
    free(tests_path);
    Graph tests_graph = {0};
    Package *tests = calloc(1, sizeof(*tests));
    if (!tests || !tests_root) {
        fputs("meo test: no source directory in this project\n", stderr);
        free(tests_root);
        free(tests);
        goto restore;
    }
    tests->src = tests_root;
    tests_graph.packages = tests;
    if (!package_discover_modules(tests)) {
        fputs("meo test: cannot discover modules under src/\n", stderr);
        package_free_graph(&tests_graph);
        goto restore;
    }
    size_t passed = 0, failed = 0;
    for (ModuleDir *module = tests->modules; module; module = module->next) {
        if (!has_suffix(module->name, "_test"))
            continue;
        const MeoSource *files = NULL;
        size_t file_count = 0;
        if (!package_load_module(&tests_graph, tests, module->name, &files, &file_count) ||
            !file_count) {
            fprintf(stderr, "meo test: cannot load test module '%s'\n", module->name);
            printf("FAIL %s\n", module->name);
            ++failed;
            continue;
        }
        MeoAnalysisSnapshot *snapshot = NULL;
        char *analysis_main_path = runner_path_for(files[0].path);
        size_t analysis_main_length = strlen(module->name) + sizeof("module ;\nvoid main() {}\n");
        char *analysis_main_text = malloc(analysis_main_length);
        MeoSource *analysis_sources = calloc(file_count + 1, sizeof(*analysis_sources));
        int analyzed = 0;
        if (analysis_main_path && analysis_main_text && analysis_sources) {
            snprintf(analysis_main_text, analysis_main_length,
                     "module %s;\nvoid main() {}\n", module->name);
            for (size_t i = 0; i < file_count; ++i)
                analysis_sources[i] = files[i];
            analysis_sources[file_count].path = analysis_main_path;
            analysis_sources[file_count].text = analysis_main_text;
            analyzed = meo_analysis_project_analyze_sources(
                service, project, analysis_sources, file_count + 1,
                &snapshot, error, sizeof(error), 1);
        }
        free(analysis_sources);
        free(analysis_main_text);
        free(analysis_main_path);
        if (!analyzed) {
            if (error[0])
                fprintf(stderr, "meo test: %s\n", error);
            printf("FAIL %s\n", module->name);
            ++failed;
            continue;
        }
        const MeoAnalysisResult *result = meo_analysis_snapshot_result(snapshot);
        print_diagnostics(result);
        if (!result->success) {
            printf("FAIL %s\n", module->name);
            ++failed;
            meo_analysis_snapshot_destroy(snapshot);
            continue;
        }
        char **test_names = NULL;
        size_t test_count = 0, test_capacity = 0;
        int valid = 1;
        for (size_t i = 0; i < result->symbol_count; ++i) {
            const MeoAnalysisSymbol *symbol = &result->symbols[i];
            if (strncmp(symbol->name, "test_", 5) || strcmp(symbol->kind, "function") ||
                (symbol->owner && symbol->owner[0]) ||
                !name_in_sources(symbol->path, files, file_count))
                continue;
            if (strcmp(symbol->type, "bool")) {
                fprintf(stderr, "meo test: %s: test function '%s' must return bool\n",
                        module->name, symbol->name);
                valid = 0;
                break;
            }
            int duplicate = 0;
            for (size_t j = 0; j < test_count; ++j)
                if (!strcmp(test_names[j], symbol->name)) {
                    duplicate = 1;
                    break;
                }
            if (duplicate)
                continue;
            if (test_count == test_capacity) {
                size_t grown = test_capacity ? test_capacity * 2 : 8;
                char **names = realloc(test_names, grown * sizeof(*names));
                if (!names) {
                    valid = 0;
                    break;
                }
                test_names = names;
                test_capacity = grown;
            }
            test_names[test_count] = strdup(symbol->name);
            if (!test_names[test_count]) {
                valid = 0;
                break;
            }
            ++test_count;
        }
        meo_analysis_snapshot_destroy(snapshot);
        if (!valid || !test_count) {
            if (valid)
                fprintf(stderr, "meo test: %s: no test_* functions returning bool found\n",
                        module->name);
            for (size_t i = 0; i < test_count; ++i)
                free(test_names[i]);
            free(test_names);
            printf("FAIL %s\n", module->name);
            ++failed;
            continue;
        }
        qsort(test_names, test_count, sizeof(*test_names), compare_names);
        char *runner = NULL;
        size_t runner_length = 0, runner_capacity = 0;
        int generated = append_format(
            &runner, &runner_length, &runner_capacity,
            "module %s;\n\nimport std.console as __meo_test_console;\n"
            "import std.process as __meo_test_process;\n\nvoid main() {\n",
            module->name);
        for (size_t i = 0; generated && i < test_count; ++i)
            generated = append_format(
                &runner, &runner_length, &runner_capacity,
                "    if (%s()) {\n"
                "        __meo_test_console.print(\"PASS %s::%s\");\n"
                "    } else {\n"
                "        __meo_test_console.print(\"FAIL %s::%s\");\n"
                "        __meo_test_process.setExitCode(1);\n"
                "    }\n",
                test_names[i], module->name, test_names[i],
                module->name, test_names[i]);
        if (generated)
            generated = append_format(&runner, &runner_length, &runner_capacity, "}\n");
        char *runner_path = generated ? runner_path_for(files[0].path) : NULL;
        const char *prefix = "__meo_test_";
        size_t output_length = strlen(prefix) + strlen(module->name) + 1;
        char *output_name = generated && runner_path ? malloc(output_length) : NULL;
        if (output_name)
            snprintf(output_name, output_length, "%s%s", prefix, module->name);
        char *entry = NULL;
        if (output_name) {
            const char *leaf = strrchr(files[0].path, '/');
            const char *backslash = strrchr(files[0].path, '\\');
            if (backslash && (!leaf || backslash > leaf))
                leaf = backslash;
            leaf = leaf ? leaf + 1 : files[0].path;
            size_t entry_length = strlen("src/") + strlen(module->name) + 1 +
                                  strlen(leaf) + 1;
            entry = malloc(entry_length);
            if (entry)
                snprintf(entry, entry_length, "src/%s/%s", module->name, leaf);
        }
        if (!generated || !runner_path || !output_name || !entry) {
            fputs("meo test: cannot generate test runner\n", stderr);
            printf("FAIL %s\n", module->name);
            ++failed;
            free(entry);
        } else {
            MeoSource runner_source = {runner_path, runner};
            MeoPackageBuildOverride override = {
                entry, &runner_source, 1, output_name, 1,
            };
            int built = build_test_sources(&override);
            if (built) {
                printf("FAIL %s\n", module->name);
                ++failed;
            } else {
                char *executable = NULL;
#ifdef _WIN32
                const char *suffix = ".exe";
#else
                const char *suffix = "";
#endif
                size_t executable_length = strlen(root_utf8) +
                    strlen("/build/") + strlen(output_name) + strlen(suffix) + 1;
                executable = malloc(executable_length);
                if (executable)
                    snprintf(executable, executable_length, "%s/build/%s%s",
                             root_utf8, output_name, suffix ? suffix : "");
                int executed = executable ? run_test_executable(executable) : -1;
                if (executed == 0) {
                    printf("PASS %s\n", module->name);
                    ++passed;
                } else {
                    if (executable && executed < 0)
                        fprintf(stderr, "meo test: %s: test executable failed to run\n",
                                module->name);
                    printf("FAIL %s\n", module->name);
                    ++failed;
                }
                free(executable);
            }
            free(entry);
        }
        free(output_name);
        free(runner_path);
        free(runner);
        for (size_t i = 0; i < test_count; ++i)
            free(test_names[i]);
        free(test_names);
    }
    package_free_graph(&tests_graph);
    printf("meo test: %zu passed, %zu failed\n", passed, failed);
    if (passed + failed == 0) {
        fputs("meo test: no tests found under src/*_test/\n", stderr);
        failed = 1;
    }
    status = failed ? 1 : 0;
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

#ifdef _WIN32
int meo_test_command_wide(int argc, wchar_t **argv) {
    if (argc > 2 && (!wcscmp(argv[2], L"--help") || !wcscmp(argv[2], L"-h"))) {
        test_usage(stdout);
        return 0;
    }
    if (argc > 3 || (argc == 3 && argv[2][0] == L'-')) {
        test_usage(stderr);
        return 2;
    }
    char *path = argc == 3 ? package_utf8(argv[2]) : NULL;
    char *cwd = NULL;
    if (!path) {
        DWORD length = GetCurrentDirectoryW(0, NULL);
        wchar_t *wide = length ? malloc((size_t)length * sizeof(*wide)) : NULL;
        if (wide && GetCurrentDirectoryW(length, wide))
            cwd = package_utf8(wide);
        free(wide);
    }
    int status = test_utf8(path, cwd);
    free(path);
    free(cwd);
    return status;
}
#else
int meo_test_command(int argc, char **argv) {
    if (argc > 2 && (!strcmp(argv[2], "--help") || !strcmp(argv[2], "-h"))) {
        test_usage(stdout);
        return 0;
    }
    if (argc > 3 || (argc == 3 && argv[2][0] == '-')) {
        test_usage(stderr);
        return 2;
    }
    char *cwd = NULL;
    if (argc == 2) {
        cwd = getcwd(NULL, 0);
        if (!cwd) {
            fputs("meo test: cannot determine current directory\n", stderr);
            return 1;
        }
    }
    int status = test_utf8(argc == 3 ? argv[2] : NULL, cwd);
    free(cwd);
    return status;
}
#endif
