#include "check_command.h"
#include "../common/source_format.h"
#include "../common/cli_options.h"
#include "../analysis/analysis_project.h"
#include "../analysis/analysis_service.h"
#include "../common/package_build_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#else
#include <unistd.h>
#endif

static void check_usage(FILE *stream) {
    fputs("usage: meo check [path]\n", stream);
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
        PackagePath *manifest = manifest_path ?
            package_canonical(manifest_path, 0) : NULL;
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

static int finish_analysis(MeoAnalysisService *service,
                           MeoAnalysisSnapshot *snapshot) {
    int status = 1;
    if (snapshot) {
        const MeoAnalysisResult *result = meo_analysis_snapshot_result(snapshot);
        print_diagnostics(result);
        if (result->success)
            status = 0;
        else if (!result->diagnostic_count)
            fputs("meo check: analysis failed without a diagnostic\n", stderr);
        meo_analysis_snapshot_destroy(snapshot);
    }
    meo_analysis_service_destroy(service);
    return status;
}

static int check_project(const char *root_utf8) {
    char error[256] = {0};
    MeoAnalysisService *service = meo_analysis_service_create();
    if (!service) {
        fputs("meo check: cannot allocate analysis service\n", stderr);
        return 1;
    }
    MeoAnalysisProject *project =
        meo_analysis_project_open(root_utf8, error, sizeof(error));
    if (!project) {
        if (error[0])
            fprintf(stderr, "meo check: %s\n", error);
        meo_analysis_service_destroy(service);
        return 1;
    }
    MeoAnalysisSnapshot *snapshot = NULL;
    int ok = meo_analysis_service_analyze_project(
        service, project, &snapshot, error, sizeof(error));
    meo_analysis_project_destroy(project);
    if (!ok) {
        if (error[0])
            fprintf(stderr, "meo check: %s\n", error);
        return finish_analysis(service, snapshot);
    }
    return finish_analysis(service, snapshot);
}

static int check_source(const char *path_utf8, const PackagePath *file) {
    int length = 0;
    char *text = package_read_file(file, &length);
    if (!text) {
        fprintf(stderr, "meo check: cannot read source '%s'\n", path_utf8);
        return 1;
    }
    MeoSource source = {path_utf8, text};
    MeoAnalysisService *service = meo_analysis_service_create();
    if (!service) {
        free(text);
        fputs("meo check: cannot allocate analysis service\n", stderr);
        return 1;
    }
    MeoAnalysisSnapshot *snapshot = NULL;
    int decided = meo_analysis_service_analyze(
        service, &source, 1, &snapshot);
    free(text);
    if (!decided) {
        fputs("meo check: analysis did not produce a decision\n", stderr);
        meo_analysis_service_destroy(service);
        return 1;
    }
    return finish_analysis(service, snapshot);
}

static int format_valid(MeoAnalysisProject *project, const char *path, const char *text) {
    MeoAnalysisService *service = meo_analysis_service_create();
    MeoAnalysisSnapshot *snapshot = NULL;
    MeoSource source = {path, text};
    char error[256] = {0};
    const char *module = project ? meo_analysis_document_module(project, path) : NULL;
    int ok = service && (project ?
        module && meo_analysis_service_override_source(service, path, text) &&
        meo_analysis_module_entry(service, project, module, &snapshot, error, sizeof(error)) :
        meo_analysis_service_analyze(service, &source, 1, &snapshot));
    const MeoAnalysisResult *result = snapshot ? meo_analysis_snapshot_result(snapshot) : NULL;
    ok = ok && result && result->success;
    if (!ok) {
        if (result && result->diagnostic_count) print_diagnostics(result);
        else fprintf(stderr, "meo fmt: %s: %s\n", path, *error ? error : "cannot analyze source");
    }
    meo_analysis_snapshot_destroy(snapshot);
    meo_analysis_service_destroy(service);
    return ok;
}

static int format_file(const PackagePath *file, const PackagePath *root, const char *mode) {
    char *path = file ? package_path_to_utf8(file) : NULL;
    char *base = root ? package_path_to_utf8(root) : NULL;
    char error[256] = {0};
    MeoAnalysisProject *project = base ? meo_analysis_project_open(base, error, sizeof(error)) : NULL;
    char *before = file ? package_read_file(file, NULL) : NULL;
    char *after = NULL;
    int status = 1;
    if (!path || strlen(path) < 5 || strcmp(path+strlen(path)-4, ".meo") ||
        !before || (root && !project)) {
        fprintf(stderr, "meo fmt: %s: %s\n", path ? path : "input",
                *error ? error : "expected a readable .meo source file");
        goto done;
    }
    if (!format_valid(project, path, before)) goto done;
    after = meo_format_source(before);
    if (!after) {
        fprintf(stderr, "meo fmt: cannot format %s\n", path);
        goto done;
    }
    int changed = strcmp(before, after) != 0;
    if (changed && !format_valid(project, path, after)) goto done;
    if (!strcmp(mode, "--check")) {
        status = changed;
        if (changed) fprintf(stderr, "%s: needs formatting\n", path);
    } else if (!strcmp(mode, "--write")) {
        status = changed && !package_replace_source(file, before, after);
        if (status) fprintf(stderr, "meo fmt: cannot safely replace %s\n", path);
    } else {
#ifdef _WIN32
        _setmode(_fileno(stdout), _O_BINARY);
#endif
        status = fputs(after, stdout) == EOF || fflush(stdout) != 0;
    }
done:
    free(before);
    free(after);
    free(path);
    free(base);
    meo_analysis_project_destroy(project);
    return status;
}

static int check_utf8(const char *path_utf8, const char *cwd_utf8, const char *mode) {
    PackagePath *argument = path_utf8 ?
        package_path_from_utf8(path_utf8) : NULL;
    if (path_utf8 && !argument)
        return 1;
    PackagePath *directory = argument ?
        package_canonical(argument, 1) : NULL;
    PackagePath *file = NULL;
    if (argument && !directory)
        file = package_canonical(argument, 0);
    if (!path_utf8 && cwd_utf8) {
        PackagePath *cwd = package_path_from_utf8(cwd_utf8);
        directory = cwd ? package_canonical(cwd, 1) : NULL;
        free(cwd);
    }
    if (!directory && !file) {
        fprintf(stderr, "meo check: cannot access path '%s'\n",
                path_utf8 ? path_utf8 : (cwd_utf8 ? cwd_utf8 : ""));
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
    if (mode) status = format_file(file, root, mode);
    else if (root) {
        char *root_utf8 = package_path_to_utf8(root);
        if (root_utf8) {
            status = check_project(root_utf8);
            free(root_utf8);
        } else {
            fputs("meo check: cannot represent project path\n", stderr);
        }
    } else if (file) {
        status = check_source(path_utf8, file);
    } else {
        fputs("meo check: cannot find meo.toml in this directory or its parents\n",
              stderr);
    }
    free(root);
    free(file_parent);
    free(directory);
    free(file);
    free(argument);
    return status;
}

static int fmt_command(int argc, const char *first, const char *second) {
    int help = argc == 3 && first && (!strcmp(first, "--help") || !strcmp(first, "-h"));
    const char *file = argc == 3 ? first : second;
    if (!first || !file || *file == '-' || (argc != 3 && (argc != 4 ||
        (strcmp(first, "--check") && strcmp(first, "--write"))))) {
        fputs("usage: meo fmt [--check|--write] file.meo\n", help ? stdout : stderr);
        return help ? 0 : 2;
    }
    return check_utf8(file, NULL, argc == 3 ? "" : first);
}

/* Manifest grammar remains in the shared driver, including requests not yet
   materialized. Package acquisition tools use this without compiling sources. */
static int check_manifest_only(const char *display) {
    PackagePath *path = package_path_from_utf8(display);
    int length = 0;
    char *text = path ? package_read_file(path, &length) : NULL;
    MeoManifest manifest = {0};
    int ok = text && meo_parse_manifest(&manifest, display, text, length);
    if (!text) fprintf(stderr, "%s: cannot read manifest\n", display);
    meo_free_manifest(&manifest); free(text); free(path);
    return ok ? 0 : 1;
}

#ifdef _WIN32
int meo_check_command_wide(int argc, wchar_t **argv) {
    if (argc == 4 && !wcscmp(argv[2], L"--manifest-only")) {
        char *path = package_utf8(argv[3]);
        int status = path ? check_manifest_only(path) : 1; free(path); return status;
    }
    if (meo_cli_command_wide(argv[1]) == MEO_CLI_COMMAND_FMT) {
        char *first = argc > 2 ? package_utf8(argv[2]) : NULL;
        char *second = argc > 3 ? package_utf8(argv[3]) : NULL;
        int status = fmt_command(argc, first, second);
        free(first);
        free(second);
        return status;
    }
    if (argc > 2 &&
        (!wcscmp(argv[2], L"--help") || !wcscmp(argv[2], L"-h"))) {
        check_usage(stdout);
        return 0;
    }
    if (argc > 3) {
        check_usage(stderr);
        return 2;
    }
    if (argc == 3 && argv[2][0] == L'-') {
        check_usage(stderr);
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
    int status = check_utf8(path, cwd, NULL);
    free(path);
    free(cwd);
    return status;
}
#else
int meo_check_command(int argc, char **argv) {
    if (argc == 4 && !strcmp(argv[2], "--manifest-only")) return check_manifest_only(argv[3]);
    if (meo_cli_command_utf8(argv[1]) == MEO_CLI_COMMAND_FMT)
        return fmt_command(argc, argc > 2 ? argv[2] : NULL, argc > 3 ? argv[3] : NULL);
    if (argc > 2 &&
        (!strcmp(argv[2], "--help") || !strcmp(argv[2], "-h"))) {
        check_usage(stdout);
        return 0;
    }
    if (argc > 3) {
        check_usage(stderr);
        return 2;
    }
    if (argc == 3 && argv[2][0] == '-') {
        check_usage(stderr);
        return 2;
    }
    char *cwd = NULL;
    if (argc == 2) {
        char *buffer = getcwd(NULL, 0);
        if (!buffer) {
            fputs("meo check: cannot determine current directory\n", stderr);
            return 1;
        }
        cwd = buffer;
    }
    int status = check_utf8(argc == 3 ? argv[2] : NULL, cwd, NULL);
    free(cwd);
    return status;
}
#endif
