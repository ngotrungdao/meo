#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "../../common/cli_commands.h"
#include "../../common/package_build.h"
#include "../../common/package_manifest.h"
#include "../../target/target.h"
#include "driver_internal.h"
#include "project_commands.h"
#include "../../toolchain/lldb_windows.h"
#include "../../toolchain/clang_windows.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static wchar_t *join_wide(const wchar_t *a, const wchar_t *b) {
    size_t a_len = wcslen(a), b_len = wcslen(b);
    if (a_len > SIZE_MAX / sizeof(wchar_t) - b_len - 3)
        return NULL;
    int slash = a_len && a[a_len - 1] != L'\\' && a[a_len - 1] != L'/';
    wchar_t *path = malloc((a_len + b_len + (size_t)slash + 1) * sizeof(*path));
    if (!path)
        return NULL;
    wcscpy(path, a);
    if (slash) {
        path[a_len] = L'\\';
        path[a_len + 1] = L'\0';
    }
    wcscat(path, b);
    return path;
}

static char *utf8_from_wide(const wchar_t *text) {
    int length = WideCharToMultiByte(CP_UTF8, 0, text, -1, NULL, 0, NULL, NULL);
    char *result = length > 0 ? malloc((size_t)length) : NULL;
    if (result && WideCharToMultiByte(CP_UTF8, 0, text, -1, result, length, NULL, NULL) <= 0) {
        free(result);
        result = NULL;
    }
    return result;
}

static wchar_t *wide_from_utf8(const char *text) {
    int length = MultiByteToWideChar(CP_UTF8, 0, text, -1, NULL, 0);
    wchar_t *result = length > 0 ? malloc((size_t)length * sizeof(*result)) : NULL;
    if (result && MultiByteToWideChar(CP_UTF8, 0, text, -1, result, length) <= 0) {
        free(result);
        result = NULL;
    }
    return result;
}

static wchar_t *current_directory(void) {
    DWORD length = GetCurrentDirectoryW(0, NULL);
    if (!length)
        return NULL;
    wchar_t *path = malloc((size_t)length * sizeof(*path));
    if (!path)
        return NULL;
    DWORD actual = GetCurrentDirectoryW(length, path);
    if (!actual || actual >= length) {
        free(path);
        return NULL;
    }
    return path;
}

static int write_new_utf8(const wchar_t *path, const char *text) {
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_NEW,
                              FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return 0;
    size_t remaining = strlen(text);
    const char *cursor = text;
    while (remaining) {
        DWORD count = remaining > (size_t)UINT32_MAX ? UINT32_MAX : (DWORD)remaining;
        DWORD written = 0;
        if (!WriteFile(file, cursor, count, &written, NULL) || !written) {
            CloseHandle(file);
            DeleteFileW(path);
            return 0;
        }
        cursor += written;
        remaining -= written;
    }
    if (!CloseHandle(file)) {
        DeleteFileW(path);
        return 0;
    }
    return 1;
}

static int windows_probe(const char *path, int search) {
    wchar_t root[32768];
    if (search == 2) {
        wchar_t *adapter = NULL;
        int ok = meo_windows_lldb_dap_find(&adapter);
        free(adapter);
        return ok;
    }
    if (search == 4) {
        DWORD n = SearchPathW(NULL, L"git.exe", NULL, 32768, root, NULL);
        return n && n < 32768;
    }
    if (!meo_windows_compiler_directory(root, 32768)) return 0;
    char leaf[256];
    int length = snprintf(leaf, sizeof leaf, "%s%s", path, search ? ".exe" : "");
    if (length < 0 || (size_t)length >= sizeof leaf) return 0;
    wchar_t *wide = wide_from_utf8(leaf);
    wchar_t *file = wide ? join_wide(root, wide) : NULL;
    DWORD attr = file ? GetFileAttributesW(file) : INVALID_FILE_ATTRIBUTES;
    free(wide);
    free(file);
    return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

int meo_windows_info(int argc, wchar_t **argv) {
    char *first = argc > 1 ? utf8_from_wide(argv[1]) : NULL;
    char *second = argc > 2 ? utf8_from_wide(argv[2]) : NULL;
    int status = ((argc > 1 && !first) || (argc > 2 && !second)) ? 1 :
        meo_cli_info(argc, first ? first : "", second ? second : "", windows_probe);
    free(first);
    free(second);
    return status;
}

int driver_windows_create_command(int argc, wchar_t **argv) {
    char *type = argc >= 3 ? utf8_from_wide(argv[2]) : NULL;
    int library = type ? meo_cli_create_kind(type) : -1;
    free(type);
    if ((argc == 3 && !wcscmp(argv[2], L"--help")) ||
        (argc == 4 && (library >= 0) && !wcscmp(argv[3], L"--help"))) {
        fputs(meo_cli_create_usage(), stdout);
        return 0;
    }
    char *name = argc == 4 && (library >= 0) ? utf8_from_wide(argv[3]) : NULL;
    if (argc != 4 || library < 0 || !name ||
        !meo_cli_valid_project_name(name)) {
        free(name);
        fputs(meo_cli_create_usage(), stderr);
        fputs("  <name> must be a valid Meo module name\n", stderr);
        return 2;
    }
    const wchar_t *directory = argv[3];
    wchar_t *source = NULL, *module = NULL;
    wchar_t *paths[MEO_CLI_TEMPLATE_COUNT] = {0};
    char *contents[MEO_CLI_TEMPLATE_COUNT] = {0};
    int written[MEO_CLI_TEMPLATE_COUNT] = {0};
    int created_directory = 0, created_source = 0, created_module = 0;
    int status = 1;
    source = join_wide(directory, L"src");
    module = source ? join_wide(source, directory) : NULL;
    if (!source || !module) {
        fputs("cannot allocate project path\n", stderr);
        goto cleanup;
    }
    if (GetFileAttributesW(directory) != INVALID_FILE_ATTRIBUTES) {
        fprintf(stderr, "cannot create project directory '%s': destination already exists\n", name);
        goto cleanup;
    }
    if (!CreateDirectoryW(directory, NULL)) {
        fprintf(stderr, "cannot create project directory '%s' (Windows error %lu)\n",
                name, GetLastError());
        goto cleanup;
    }
    created_directory = 1;
    if (!CreateDirectoryW(source, NULL)) {
        fprintf(stderr, "cannot create project source directory (Windows error %lu)\n", GetLastError());
        goto cleanup;
    }
    created_source = 1;
    if (!CreateDirectoryW(module, NULL)) {
        fprintf(stderr, "cannot create project module directory (Windows error %lu)\n", GetLastError());
        goto cleanup;
    }
    created_module = 1;
    int count = library ? MEO_CLI_TEMPLATE_COUNT : MEO_CLI_EXAMPLE_DIR;
    for (int kind = 0; kind < count; ++kind) {
        if (!meo_cli_directory(kind)) contents[kind] = meo_cli_template_file(kind, name, library);
        char relative[512];
        if ((!meo_cli_directory(kind) && !contents[kind]) || !meo_cli_template_relative_path(kind, name, relative, sizeof(relative))) {
            fputs("cannot prepare project template\n", stderr);
            goto cleanup;
        }
        if (kind == MEO_CLI_TEMPLATE_MAIN) {
            paths[kind] = join_wide(module, L"main.meo");
        } else {
            wchar_t *leaf = wide_from_utf8(relative);
            paths[kind] = leaf ? join_wide(directory, leaf) : NULL;
            free(leaf);
        }
        if (!paths[kind]) {
            fputs("cannot allocate project file path\n", stderr);
            goto cleanup;
        }
        if (meo_cli_directory(kind)) {
            if (!CreateDirectoryW(paths[kind], NULL)) {
                fputs("cannot create template directory\n", stderr);
                goto cleanup;
            }
            written[kind] = 1;
            continue;
        }
        if (!write_new_utf8(paths[kind], contents[kind])) {
            fprintf(stderr, "cannot write project file (Windows error %lu)\n", GetLastError());
            goto cleanup;
        }
        written[kind] = 1;
    }
    printf("Created %s\nNext: cd %s%s && meo %s\n", name, name, library ? "/example" : "", library ? "test" : "run");
    status = 0;
cleanup:
    for (int kind = MEO_CLI_TEMPLATE_COUNT - 1; kind >= 0; --kind) {
        if (status && written[kind]) {
            if (meo_cli_directory(kind)) RemoveDirectoryW(paths[kind]);
            else DeleteFileW(paths[kind]);
        }
        free(paths[kind]);
        free(contents[kind]);
    }
    if (status && created_module)
        RemoveDirectoryW(module);
    if (status && created_source)
        RemoveDirectoryW(source);
    if (status && created_directory)
        RemoveDirectoryW(directory);
    free(module);
    free(source);
    free(name);
    return status;
}

static wchar_t *discover_project_root(const wchar_t *start) {
    wchar_t *root = _wcsdup(start);
    if (!root)
        return NULL;
    for (;;) {
        wchar_t *manifest = join_wide(root, L"meo.toml");
        if (!manifest) {
            free(root);
            return NULL;
        }
        DWORD attributes = GetFileAttributesW(manifest);
        free(manifest);
        if (attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY))
            return root;
        size_t length = wcslen(root);
        while (length > 1 && (root[length - 1] == L'\\' || root[length - 1] == L'/'))
            root[--length] = L'\0';
        wchar_t *slash = wcsrchr(root, L'\\');
        wchar_t *forward = wcsrchr(root, L'/');
        if (forward && (!slash || forward > slash))
            slash = forward;
        if (!slash || slash == root || (slash == root + 2 && root[1] == L':')) {
            free(root);
            return NULL;
        }
        *slash = L'\0';
    }
}

static int read_manifest(const wchar_t *path, char **text, int *length, char **display) {
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return 0;
    LARGE_INTEGER size;
    if (!GetFileSizeEx(file, &size) || size.QuadPart < 0 || size.QuadPart > INT32_MAX) {
        CloseHandle(file);
        return 0;
    }
    char *data = malloc((size_t)size.QuadPart + 1);
    if (!data) {
        CloseHandle(file);
        return 0;
    }
    size_t total = 0;
    while (total < (size_t)size.QuadPart) {
        DWORD count = (DWORD)((size_t)size.QuadPart - total);
        DWORD read = 0;
        if (!ReadFile(file, data + total, count, &read, NULL) || !read) {
            free(data);
            CloseHandle(file);
            return 0;
        }
        total += read;
    }
    CloseHandle(file);
    data[total] = '\0';
    char *path_text = utf8_from_wide(path);
    if (!path_text) {
        free(data);
        return 0;
    }
    *text = data;
    *length = (int)total;
    *display = path_text;
    return 1;
}

static int run_usage(void) {
    fputs("usage: meo run [--] [program arguments...]\n", stderr);
    return 2;
}

typedef struct {
    wchar_t *text;
    size_t length, capacity;
} CommandLine;

static int command_line_append(CommandLine *line, wchar_t c) {
    if (line->length + 1 >= line->capacity) {
        size_t capacity = line->capacity ? line->capacity * 2 : 256;
        wchar_t *text = realloc(line->text, capacity * sizeof(*text));
        if (!text)
            return 0;
        line->text = text;
        line->capacity = capacity;
    }
    line->text[line->length++] = c;
    line->text[line->length] = L'\0';
    return 1;
}

static int command_line_repeat(CommandLine *line, wchar_t c, size_t count) {
    for (size_t i = 0; i < count; ++i)
        if (!command_line_append(line, c))
            return 0;
    return 1;
}

static int command_line_argument(CommandLine *line, const wchar_t *argument) {
    int quote = !*argument;
    for (const wchar_t *at = argument; *at && !quote; ++at)
        if (*at == L' ' || *at == L'\t' || *at == L'"')
            quote = 1;
    if (!quote) {
        for (const wchar_t *at = argument; *at; ++at)
            if (!command_line_append(line, *at))
                return 0;
        return 1;
    }
    if (!command_line_append(line, L'"'))
        return 0;
    size_t backslashes = 0;
    const wchar_t *at = argument;
    for (;;) {
        if (*at == L'\\') {
            ++backslashes;
            ++at;
        } else if (*at == L'"') {
            if (!command_line_repeat(line, L'\\', backslashes * 2 + 1) ||
                !command_line_append(line, L'"'))
                return 0;
            backslashes = 0;
            ++at;
        } else if (!*at) {
            if (!command_line_repeat(line, L'\\', backslashes * 2))
                return 0;
            break;
        } else {
            if (!command_line_repeat(line, L'\\', backslashes) ||
                !command_line_append(line, *at))
                return 0;
            backslashes = 0;
            ++at;
        }
    }
    if (!command_line_append(line, L'"'))
        return 0;
    return 1;
}

/* Only launch mechanics here; command grammar and policy belong to the tool. */
static BOOL WINAPI package_console_interrupt(DWORD event) {
    return event == CTRL_C_EVENT || event == CTRL_BREAK_EVENT;
}

int driver_windows_package_command(int argc, wchar_t **argv) {
    wchar_t self[32768], tool[32768];
    DWORD n = GetModuleFileNameW(NULL, self, 32768);
    if (!n || n >= 32768) return 1;
    DWORD selected = GetEnvironmentVariableW(L"MEO_PACKAGE_TOOL", tool, 32768);
    if (selected >= 32768) return 1;
    if (!selected) {
        wcscpy(tool, self);
        wchar_t *leaf = wcsrchr(tool, L'\\');
        if (!leaf) return 1;
        wcscpy(leaf + 1, L"meo-package.exe");
        if (GetFileAttributesW(tool) == INVALID_FILE_ATTRIBUTES) {
            wchar_t root[32768];
            DWORD length = GetEnvironmentVariableW(L"MEO_TOOLCHAIN_ROOT", root, 32768);
            if (length && length < 32740) {
                swprintf(tool, 32768, L"%ls\\meo-package.exe", root);
            }
            if (GetFileAttributesW(tool) == INVALID_FILE_ATTRIBUTES) {
                if (!SearchPathW(NULL, L"meo-package.exe", NULL, 32768, tool, NULL)) {
                    fputs("shared package tool missing; install meo-package or set MEO_PACKAGE_TOOL\n", stderr);return 1;
                }
            }
        }
    }
    if (!(tool[0] && ((tool[1] == L':' && (tool[2] == L'\\' || tool[2] == L'/')) || (tool[0] == L'\\' && tool[1] == L'\\')))) {
        fputs("MEO_PACKAGE_TOOL must be an absolute executable path\n", stderr);return 1;
    }
    CommandLine line = {0};
    const wchar_t *prefix[] = {tool, L"--compiler", self};
    int ok = 1;
    for (int i = 0; ok && i < 3; ++i)
        ok = (!i || command_line_append(&line, L' ')) && command_line_argument(&line, prefix[i]);
    for (int i = 2; ok && i < argc; ++i)
        ok = command_line_append(&line, L' ') && command_line_argument(&line, argv[i]);
    if (!ok) {free(line.text);return 1;}
    STARTUPINFOW launch = {0};PROCESS_INFORMATION child = {0};launch.cb = sizeof launch;
    HANDLE job = CreateJobObjectW(NULL, NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {0};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job || !SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits) ||
        !SetConsoleCtrlHandler(package_console_interrupt, TRUE)) {
        fprintf(stderr, "cannot contain shared package process (Windows error %lu)\n", GetLastError());
        if (job) CloseHandle(job);
        free(line.text);return 1;
    }
    int status = 1;
    if (!CreateProcessW(tool, line.text, NULL, NULL, TRUE, CREATE_SUSPENDED, NULL, NULL, &launch, &child)) {
        fprintf(stderr, "cannot start shared package tool (Windows error %lu)\n", GetLastError());
    } else if (!AssignProcessToJobObject(job, child.hProcess) || ResumeThread(child.hThread) == (DWORD)-1) {
        fprintf(stderr, "cannot contain shared package tool (Windows error %lu)\n", GetLastError());
        TerminateProcess(child.hProcess, 1);
        WaitForSingleObject(child.hProcess, INFINITE);
        CloseHandle(child.hThread);CloseHandle(child.hProcess);
    } else {
        DWORD result = 1;
        if (WaitForSingleObject(child.hProcess, INFINITE) == WAIT_OBJECT_0 && GetExitCodeProcess(child.hProcess, &result)) status = (int)result;
        CloseHandle(child.hThread);CloseHandle(child.hProcess);
    }
    CloseHandle(job);
    if (!SetConsoleCtrlHandler(package_console_interrupt, FALSE)) {
        fprintf(stderr, "cannot restore package console handler (Windows error %lu)\n", GetLastError());status = 1;
    }
    free(line.text);return status;
}

int driver_windows_run_command(int argc, wchar_t **argv) {
    if (argc == 3 && !wcscmp(argv[2], L"--help")) {
        fputs("usage: meo run [--] [program arguments...]\n", stdout);
        return 0;
    }
    int first_argument = argc;
    for (int i = 2; i < argc; ++i) {
        if (!wcscmp(argv[i], L"--")) {
            first_argument = i + 1;
            break;
        }
        return run_usage();
    }
    wchar_t *cwd = current_directory();
    wchar_t *root = cwd ? discover_project_root(cwd) : NULL;
    if (!root) {
        fputs("cannot find meo.toml in this directory or its parents\n", stderr);
        free(cwd);
        return 1;
    }
    wchar_t *manifest_path = join_wide(root, L"meo.toml");
    char *manifest_text = NULL, *manifest_display = NULL;
    int manifest_length = 0;
    MeoManifest manifest = {0};
    wchar_t *name = NULL, *build = NULL, *leaf = NULL, *executable = NULL, *command_line = NULL;
    int status = 1, restored = 0;
    if (!manifest_path || !read_manifest(manifest_path, &manifest_text, &manifest_length, &manifest_display)) {
        fputs("cannot read project manifest\n", stderr);
        goto cleanup;
    }
    if (!meo_parse_manifest(&manifest, manifest_display, manifest_text, manifest_length))
        goto cleanup;
    if (!manifest.kind || strcmp(manifest.kind, "application")) {
        fprintf(stderr, "%s: run requires an application package\n", manifest_display);
        goto cleanup;
    }
    if (!manifest.name || !*manifest.name) {
        fprintf(stderr, "%s: application package has no name\n", manifest_display);
        goto cleanup;
    }
    name = wide_from_utf8(manifest.name);
    build = join_wide(root, L"build");
    const char *suffix = meo_current_target()->executable_suffix;
    leaf = name && suffix ? malloc((wcslen(name) + strlen(suffix) + 1) * sizeof(*leaf)) : NULL;
    if (!build || !leaf) {
        fputs("cannot prepare application path\n", stderr);
        goto cleanup;
    }
    wcscpy(leaf, name);
    size_t name_length = wcslen(leaf);
    for (size_t i = 0; suffix[i]; ++i)
        leaf[name_length + i] = (wchar_t)(unsigned char)suffix[i];
    leaf[name_length + strlen(suffix)] = L'\0';
    executable = join_wide(build, leaf);
    if (!executable) {
        fputs("cannot prepare application path\n", stderr);
        goto cleanup;
    }
    if (!SetCurrentDirectoryW(root)) {
        fprintf(stderr, "cannot enter project directory (Windows error %lu)\n", GetLastError());
        goto cleanup;
    }
    status = meo_build_package(driver_build_native_package, 0, 0, 0, NULL, 0, 0,
                               MEO_BUILD_PROFILE_NORMAL, NULL);
    restored = SetCurrentDirectoryW(cwd);
    if (!restored) {
        fprintf(stderr, "cannot restore working directory (Windows error %lu)\n", GetLastError());
        status = 1;
    }
    if (status)
        goto cleanup;
    DWORD attributes = GetFileAttributesW(executable);
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY)) {
        fputs("package build did not publish an executable\n", stderr);
        status = 1;
        goto cleanup;
    }
    CommandLine line = {0};
    if (!command_line_argument(&line, executable)) {
        free(line.text);
        fputs("cannot allocate program command line\n", stderr);
        status = 1;
        goto cleanup;
    }
    for (int i = first_argument; i < argc; ++i) {
        if (!command_line_append(&line, L' ') || !command_line_argument(&line, argv[i])) {
            free(line.text);
            fputs("cannot allocate program command line\n", stderr);
            status = 1;
            goto cleanup;
        }
    }
    command_line = line.text;
    STARTUPINFOW launch = {0};
    PROCESS_INFORMATION child = {0};
    launch.cb = sizeof(launch);
    if (!CreateProcessW(executable, command_line, NULL, NULL, TRUE, 0, NULL, NULL, &launch, &child)) {
        fprintf(stderr, "cannot start program (Windows error %lu)\n", GetLastError());
        status = 1;
        goto cleanup;
    }
    WaitForSingleObject(child.hProcess, INFINITE);
    DWORD exit_code = 1;
    if (!GetExitCodeProcess(child.hProcess, &exit_code)) {
        fprintf(stderr, "cannot read program exit status (Windows error %lu)\n", GetLastError());
        exit_code = 1;
    }
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    status = (int)exit_code;
cleanup:
    meo_free_manifest(&manifest);
    free(command_line);
    free(executable);
    free(leaf);
    free(build);
    free(name);
    free(manifest_display);
    free(manifest_text);
    free(manifest_path);
    free(root);
    free(cwd);
    return status;
}
