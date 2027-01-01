#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "../../common/debug_plan.h"
#include "../../test/test_command.h"
#include "../../common/package_manifest.h"
#include "../../debug/dap_message.h"
#include "../../debug/dap_server.h"
#include "../../debug/debug_view.h"
#include "../../target/target.h"
#include "../../toolchain/lldb_windows.h"
#include "driver_internal.h"
#include "debug_session.h"
#include "debug_files.h"

typedef struct {
    FILE *file;
    CRITICAL_SECTION *lock;
} WindowsAdapterWriter;

typedef struct {
    FILE *adapter_input;
    const MeoDebugPlan *plan;
    MeoDebugView *view;
    WindowsAdapterWriter *writer;
} WindowsDapPump;

static int adapter_write(void *data, const char *body, size_t length) {
    WindowsAdapterWriter *writer = data;
    EnterCriticalSection(writer->lock);
    int ok = writer->file && meo_dap_write_message(writer->file, body, length);
    LeaveCriticalSection(writer->lock);
    return ok;
}

static DWORD WINAPI pump_thread(LPVOID parameter) {
    WindowsDapPump *pump = parameter;
    char error[512];
    int ok = meo_dap_server_pump(stdin, adapter_write, pump->writer, pump->plan, pump->view,
                                 error, sizeof(error));
    if (!ok)
        fprintf(stderr, "meo debug: %s\n", error[0] ? error : "DAP forwarding failed\n");
    EnterCriticalSection(pump->writer->lock);
    pump->writer->file = NULL;
    fclose(pump->adapter_input);
    LeaveCriticalSection(pump->writer->lock);
    return 0;
}

static char *resolve_source(const char *path) {
    wchar_t *input = wide_from_utf8(path);
    if (!input) return NULL;
    DWORD size = GetLongPathNameW(input, NULL, 0);
    wchar_t *expanded = size ? calloc(size, sizeof(*expanded)) : NULL;
    DWORD written = expanded ? GetLongPathNameW(input, expanded, size) : 0;
    char *result = written && written < size ? driver_utf8_path(expanded) : NULL;
    free(expanded);
    free(input);
    return result;
}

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

static char *read_manifest_wide(const wchar_t *path, int *length) {
    FILE *file = _wfopen(path, L"rb");
    if (!file)
        return NULL;
    if (fseek(file, 0, SEEK_END)) {
        fclose(file);
        return NULL;
    }
    long end = ftell(file);
    if (end < 0 || end > INT32_MAX || fseek(file, 0, SEEK_SET)) {
        fclose(file);
        return NULL;
    }
    char *text = malloc((size_t)end + 1);
    if (!text) {
        fclose(file);
        return NULL;
    }
    size_t got = fread(text, 1, (size_t)end, file);
    if (fclose(file) || got != (size_t)end) {
        free(text);
        return NULL;
    }
    text[got] = '\0';
    *length = (int)got;
    return text;
}

static wchar_t *discover_root(const wchar_t *start) {
    wchar_t *root = _wcsdup(start);
    if (!root)
        return NULL;
    for (;;) {
        wchar_t *manifest = join_wide(root, L"meo.toml");
        DWORD attributes = manifest ? GetFileAttributesW(manifest) : INVALID_FILE_ATTRIBUTES;
        free(manifest);
        if (attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY))
            return root;
        size_t length = wcslen(root);
        while (length > 1 && (root[length - 1] == L'\\' || root[length - 1] == L'/'))
            root[--length] = L'\0';
        wchar_t *slash = wcsrchr(root, L'\\');
        wchar_t *other = wcsrchr(root, L'/');
        if (!slash || (other && other > slash))
            slash = other;
        if (!slash || slash == root) {
            free(root);
            return NULL;
        }
        *slash = L'\0';
    }
}

static void debug_usage(FILE *stream) {
    fputs("usage: meo debug --adapter-path\n       meo debug --dap [--test module::test_name | -- program arguments...]\n", stream);
}

static int find_adapter(wchar_t **path) {
    if (meo_windows_lldb_dap_find(path))
        return 1;
    fputs("meo debug: LLDB DAP not found; install the full Windows bundle or set MEO_LLDB_DAP to an executable path\n", stderr);
    return 0;
}

int meo_windows_debug_command(int argc, wchar_t **argv, MeoWindowsDebugBuild build) {
    _putenv_s("MEO_DEBUG_EXCEPTION_MARKER", "1");
    if (argc == 3 && !wcscmp(argv[2], L"--help")) {
        debug_usage(stdout);
        return 0;
    }
    size_t first_argument = 0;
    int mode = meo_debug_parse_wide(argc, argv, &first_argument);
    if (mode == MEO_DEBUG_ADAPTER_PATH) {
        wchar_t *selected = NULL;
        if (!find_adapter(&selected)) return 1;
        char *display = driver_utf8_path(selected);
        free(selected);
        if (!display) return 1;
        puts(display);
        free(display);
        return 0;
    }
    if (mode == MEO_DEBUG_INVALID) {
        debug_usage(stderr);
        return 2;
    }
    wchar_t *cwd = current_directory();
    wchar_t *root = cwd ? discover_root(cwd) : NULL;
    if (!root) {
        fputs("meo debug: cannot find meo.toml in this directory or its parents\n", stderr);
        free(cwd);
        return 1;
    }
    wchar_t *manifest_path = join_wide(root, L"meo.toml");
    char *manifest_display = manifest_path ? driver_utf8_path(manifest_path) : NULL;
    int manifest_length = 0;
    char *manifest_text = manifest_path ?
        read_manifest_wide(manifest_path, &manifest_length) : NULL;
    MeoManifest manifest = {0};
    wchar_t *name = NULL, *build_dir = NULL, *debug_dir = NULL, *leaf = NULL;
    wchar_t *executable = NULL, *map_path = NULL, *adapter = NULL;
    char *program = NULL, *cwd_utf8 = NULL, *adapter_utf8 = NULL;
    char **program_arguments = NULL;
    MeoDebugPlan plan = {0};
    MeoDebugView *view = NULL;
    int status = 1;
    if (!manifest_text || !meo_parse_manifest(&manifest, manifest_display, manifest_text,
                                               manifest_length)) {
        fputs("meo debug: cannot read project manifest\n", stderr);
        goto cleanup;
    }
    if (!manifest.kind || strcmp(manifest.kind, "application")) {
        fprintf(stderr, "meo debug: %s: debug requires an application package\n",
                manifest_display ? manifest_display : "<manifest>");
        goto cleanup;
    }
    if (!manifest.name || !*manifest.name) {
        fprintf(stderr, "meo debug: %s: application package has no name\n",
                manifest_display ? manifest_display : "<manifest>");
        goto cleanup;
    }
    if (!find_adapter(&adapter)) {
        goto cleanup;
    }
    if (!SetCurrentDirectoryW(root)) {
        fprintf(stderr, "meo debug: cannot enter project directory (Windows error %lu)\n",
                GetLastError());
        goto cleanup;
    }
    char *test_name = NULL;
    char *selector = mode == MEO_DEBUG_TEST ? driver_utf8_path(argv[4]) : NULL;
    int build_status = mode == MEO_DEBUG_TEST
        ? (!selector || meo_test_debug_build(selector, &test_name)) : build();
    free(selector);
    name = !build_status ? wide_from_utf8(test_name ? test_name : manifest.name) : NULL;
    free(test_name);
    if (!SetCurrentDirectoryW(cwd)) {
        fprintf(stderr, "meo debug: cannot restore working directory (Windows error %lu)\n",
                GetLastError());
        build_status = 1;
    }
    if (build_status)
        goto cleanup;
    build_dir = join_wide(root, L"build");
    debug_dir = build_dir ? join_wide(build_dir, L"debug") : NULL;
    const char *suffix = meo_current_target()->executable_suffix;
    size_t name_length = name ? wcslen(name) : 0, suffix_length = suffix ? strlen(suffix) : 0;
    leaf = name && suffix_length < SIZE_MAX / sizeof(wchar_t) - name_length - 1 ?
        malloc((name_length + suffix_length + 1) * sizeof(*leaf)) : NULL;
    if (leaf) {
        wcscpy(leaf, name);
        for (size_t i = 0; i < suffix_length; ++i)
            leaf[name_length + i] = (wchar_t)(unsigned char)suffix[i];
        leaf[name_length + suffix_length] = L'\0';
    }
    executable = leaf && debug_dir ? join_wide(debug_dir, leaf) : NULL;
    map_path = name && debug_dir ? malloc((wcslen(debug_dir) + wcslen(name) + 16) *
                                         sizeof(*map_path)) : NULL;
    if (map_path)
        swprintf(map_path, wcslen(debug_dir) + wcslen(name) + 16,
                 L"%ls\\%ls.meodbg.json", debug_dir, name);
    if (!name || !debug_dir || !leaf || !executable || !map_path) {
        fputs("meo debug: cannot prepare debug artifact paths\n", stderr);
        goto cleanup;
    }
    DWORD executable_attributes = GetFileAttributesW(executable);
    DWORD map_attributes = GetFileAttributesW(map_path);
    if (executable_attributes == INVALID_FILE_ATTRIBUTES ||
        (executable_attributes & FILE_ATTRIBUTE_DIRECTORY)) {
        fputs("meo debug: debug build did not publish an executable\n", stderr);
        goto cleanup;
    }
    if (map_attributes == INVALID_FILE_ATTRIBUTES || (map_attributes & FILE_ATTRIBUTE_DIRECTORY)) {
        char *map_display = driver_utf8_path(map_path);
        fprintf(stderr, "meo debug: debug build did not publish a map: %s\n",
                map_display ? map_display : "<map>");
        free(map_display);
        goto cleanup;
    }
    char *map_utf8 = driver_utf8_path(map_path);
    char view_error[512];
    if (!map_utf8 || !(view = meo_debug_view_create(map_utf8, view_error, sizeof(view_error)))) {
        free(map_utf8);
        fprintf(stderr, "meo debug: cannot prepare Meo debug presentation: %s\n",
                view_error[0] ? view_error : "unknown error");
        goto cleanup;
    }
    free(map_utf8);
    meo_debug_view_set_resolver(view, resolve_source);
    if (mode == MEO_DEBUG_TEST)
        meo_debug_view_hide_runner(view);
    program = driver_utf8_path(executable);
    char *invocation_cwd = driver_utf8_path(cwd);
    cwd_utf8 = invocation_cwd ? meo_manifest_debug_directory(&manifest, manifest_display, invocation_cwd) : NULL;
    free(invocation_cwd);
    adapter_utf8 = driver_utf8_path(adapter);
    size_t argument_count = (size_t)argc - first_argument;
    program_arguments = calloc(argument_count + 1, sizeof(*program_arguments));
    if (!program || !cwd_utf8 || !adapter_utf8 || !program_arguments) {
        fputs("meo debug: cannot allocate debug launch paths\n", stderr);
        goto cleanup;
    }
    for (size_t i = 0; i < argument_count; ++i) {
        program_arguments[i] = driver_utf8_path(argv[first_argument + i]);
        if (!program_arguments[i]) {
            fputs("meo debug: cannot encode a program argument\n", stderr);
            goto cleanup;
        }
    }
    plan.program = program;
    plan.cwd = cwd_utf8;
    plan.program_arguments = (const char *const *)program_arguments;
    plan.program_argument_count = argument_count;
    plan.adapter = adapter_utf8;
    SECURITY_ATTRIBUTES attributes = {sizeof(attributes), NULL, TRUE};
    HANDLE input_read = INVALID_HANDLE_VALUE, input_write = INVALID_HANDLE_VALUE;
    HANDLE output_read = INVALID_HANDLE_VALUE, output_write = INVALID_HANDLE_VALUE;
    if (!CreatePipe(&input_read, &input_write, &attributes, 0) ||
        !SetHandleInformation(input_write, HANDLE_FLAG_INHERIT, 0) ||
        !CreatePipe(&output_read, &output_write, &attributes, 0) ||
        !SetHandleInformation(output_read, HANDLE_FLAG_INHERIT, 0)) {
        fputs("meo debug: cannot create adapter pipes\n", stderr);
        if (input_read != INVALID_HANDLE_VALUE)
            CloseHandle(input_read);
        if (input_write != INVALID_HANDLE_VALUE)
            CloseHandle(input_write);
        if (output_read != INVALID_HANDLE_VALUE)
            CloseHandle(output_read);
        if (output_write != INVALID_HANDLE_VALUE)
            CloseHandle(output_write);
        goto cleanup;
    }
    wchar_t *command_line = malloc((wcslen(adapter) * 2 + 64) * sizeof(*command_line));
    if (!command_line) {
        CloseHandle(input_read);
        CloseHandle(input_write);
        CloseHandle(output_read);
        CloseHandle(output_write);
        fputs("meo debug: cannot allocate adapter command line\n", stderr);
        goto cleanup;
    }
    swprintf(command_line, wcslen(adapter) * 2 + 64, L"\"%ls\" --no-lldbinit", adapter);
    STARTUPINFOW launch = {0};
    launch.cb = sizeof(launch);
    launch.dwFlags = STARTF_USESTDHANDLES;
    launch.hStdInput = input_read;
    launch.hStdOutput = output_write;
    launch.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    SetHandleInformation(launch.hStdError, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    PROCESS_INFORMATION child = {0};
    fflush(stdout);
    /* LLDB 23's server can acknowledge detach and then kill the debuggee.
       Default to the native Windows plugin. Keep an explicit caller setting
       and restore the environment before starting either DAP pump. */
    const wchar_t *plugin_key = L"LLDB_USE_LLDB_SERVER";
    int use_native = !GetEnvironmentVariableW(plugin_key, NULL, 0) &&
                     GetLastError() == ERROR_ENVVAR_NOT_FOUND;
    BOOL started = (!use_native || SetEnvironmentVariableW(plugin_key, L"0")) &&
                   CreateProcessW(adapter, command_line, NULL, NULL, TRUE, CREATE_NO_WINDOW,
                                  NULL, NULL, &launch, &child);
    DWORD launch_error = GetLastError();
    if (use_native)
        SetEnvironmentVariableW(plugin_key, NULL);
    if (!started) {
        fprintf(stderr, "meo debug: cannot start LLDB DAP '%s' (Windows error %lu); check MEO_LLDB_DAP and runtime DLLs\n", adapter_utf8, launch_error);
        free(command_line);
        CloseHandle(input_read);
        CloseHandle(input_write);
        CloseHandle(output_read);
        CloseHandle(output_write);
        goto cleanup;
    }
    free(command_line);
    CloseHandle(input_read);
    CloseHandle(output_write);
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
    int adapter_fd = _open_osfhandle((intptr_t)input_write, _O_WRONLY | _O_BINARY);
    FILE *adapter_input = adapter_fd >= 0 ? _fdopen(adapter_fd, "wb") : NULL;
    if (!adapter_input) {
        if (adapter_fd >= 0)
            _close(adapter_fd);
        else
            CloseHandle(input_write);
        TerminateProcess(child.hProcess, 1);
        WaitForSingleObject(child.hProcess, INFINITE);
        CloseHandle(child.hThread);
        CloseHandle(child.hProcess);
        CloseHandle(output_read);
        fputs("meo debug: cannot prepare adapter input stream\n", stderr);
        goto cleanup;
    }
    int output_fd = _open_osfhandle((intptr_t)output_read, _O_RDONLY | _O_BINARY);
    FILE *adapter_output = output_fd >= 0 ? _fdopen(output_fd, "rb") : NULL;
    if (!adapter_output) {
        if (output_fd >= 0)
            _close(output_fd);
        else
            CloseHandle(output_read);
        TerminateProcess(child.hProcess, 1);
        WaitForSingleObject(child.hProcess, INFINITE);
        fclose(adapter_input);
        CloseHandle(child.hThread);
        CloseHandle(child.hProcess);
        fputs("meo debug: cannot prepare adapter output stream\n", stderr);
        goto cleanup;
    }
    CRITICAL_SECTION adapter_write_lock;
    InitializeCriticalSection(&adapter_write_lock);
    WindowsAdapterWriter adapter_writer = {adapter_input, &adapter_write_lock};
    meo_debug_view_set_writer(view, adapter_write, &adapter_writer);
    WindowsDapPump pump = {adapter_input, &plan, view, &adapter_writer};
    HANDLE thread = CreateThread(NULL, 0, pump_thread, &pump, 0, NULL);
    if (!thread) {
        TerminateProcess(child.hProcess, 1);
        WaitForSingleObject(child.hProcess, INFINITE);
        fclose(adapter_input);
        fclose(adapter_output);
        CloseHandle(child.hThread);
        CloseHandle(child.hProcess);
        DeleteCriticalSection(&adapter_write_lock);
        fputs("meo debug: cannot start DAP request forwarding\n", stderr);
        goto cleanup;
    }
    int adapter_pipe_ok = 1;
    for (;;) {
        MeoDapMessage message = {0};
        char error[512];
        int read = meo_dap_read_message(adapter_output, &message, error, sizeof(error));
        if (!read) {
            adapter_pipe_ok = !ferror(adapter_output) && !error[0];
            break;
        }
        if (read < 0) {
            fprintf(stderr, "meo debug: invalid DAP response from adapter: %s\n", error);
            adapter_pipe_ok = 0;
            break;
        }
        char *translated = NULL;
        size_t translated_length = 0;
        int changed = meo_debug_view_translate(view, message.body, message.length,
                                               &translated, &translated_length,
                                               error, sizeof(error));
        if (changed == 2) {
            meo_dap_message_dispose(&message);
            continue;
        }
        if (changed < 0) {
            fprintf(stderr, "meo debug: cannot present debugger response: %s\n", error);
            meo_dap_message_dispose(&message);
            adapter_pipe_ok = 0;
            break;
        }
        const char *outgoing = changed ? translated : message.body;
        size_t outgoing_length = changed ? translated_length : message.length;
        int written = meo_dap_write_message(stdout, outgoing, outgoing_length);
        free(translated);
        meo_dap_message_dispose(&message);
        if (!written) {
            fputs("meo debug: cannot write DAP response\n", stderr);
            adapter_pipe_ok = 0;
            break;
        }
    }
    fclose(adapter_output);
    if (!adapter_pipe_ok)
        TerminateProcess(child.hProcess, 1);
    WaitForSingleObject(child.hProcess, INFINITE);
    DWORD exit_code = 1;
    if (!GetExitCodeProcess(child.hProcess, &exit_code)) {
        fputs("meo debug: cannot read LLDB DAP exit status\n", stderr);
        exit_code = 1;
    }
    if (exit_code)
        fprintf(stderr, "meo debug: LLDB DAP %s exited with status %lu; check adapter compatibility and DLLs\n", adapter_utf8, (unsigned long)exit_code);
    /* Interrupt a pending client read without abandoning CRT locks. */
    while (WaitForSingleObject(thread, 100) == WAIT_TIMEOUT)
        CancelSynchronousIo(thread);
    DeleteCriticalSection(&adapter_write_lock);
    CloseHandle(thread);
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    status = (int)exit_code;
cleanup:
    if (program_arguments) {
        for (size_t i = 0; program_arguments[i]; ++i)
            free(program_arguments[i]);
    }
    free(program_arguments);
    free(adapter_utf8);
    free(cwd_utf8);
    free(program);
    free(adapter);
    free(map_path);
    free(executable);
    free(leaf);
    free(debug_dir);
    free(build_dir);
    free(name);
    free(manifest_text);
    free(manifest_display);
    free(manifest_path);
    free(root);
    free(cwd);
    meo_debug_view_destroy(view);
    meo_free_manifest(&manifest);
    return status;
}
