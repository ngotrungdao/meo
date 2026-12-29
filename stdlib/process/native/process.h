#ifndef MEO_STD_PROCESS_H
#define MEO_STD_PROCESS_H
#include <stdint.h>
#include <string.h>
#include <errno.h>
#define MEO_HOST_STARTUP 1
// meo:auto
static void meo_process_set_exit_code(uint32_t code);
static void meoProcessExit(uint32_t code) { meo_process_set_exit_code(code); }
// meo:end

#ifdef _WIN32
#include <windows.h>
// meo:auto
typedef LPWSTR *(WINAPI *MeoCommandLineToArgv)(LPCWSTR, int *);
static DWORD meo_arg_error_code(void) {
    DWORD code = GetLastError(); return code ? code : ERROR_GEN_FAILURE;
}
static WCHAR **meo_arg_arguments(DWORD *error, int *count) {
    HMODULE library = LoadLibraryExW(L"shell32.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!library) { *error = meo_arg_error_code(); return NULL; }
    MeoCommandLineToArgv parse = (MeoCommandLineToArgv)GetProcAddress(library, "CommandLineToArgvW");
    if (!parse) {
        *error = meo_arg_error_code();
        FreeLibrary(library); return NULL;
    }
    WCHAR **arguments = parse(GetCommandLineW(), count);
    DWORD code = arguments ? 0 : meo_arg_error_code();
    if (!FreeLibrary(library) && !code) code = meo_arg_error_code();
    if (arguments && *count < 1 && !code) code = ERROR_INVALID_DATA;
    if (code) {
        if (arguments) LocalFree(arguments);
        *error = code; return NULL;
    }
    return arguments;
}
#ifdef MEO_WINDOWS_WMAIN
/* Borrow only the CRT's process-lifetime vector. Publish before scheduling
   any tasks. Never store pointers into a caller's output buffer. */
static int meo_arg_count;
static WCHAR **meo_arg_wide;
static void meo_arg_start(int count, WCHAR **args) {
    if (count < 1 || !args) return;
    const WCHAR *p = GetCommandLineW();
    /* The shell treats the executable separately. Leave nonstandard
       executable quoting and adjacent quotes to the original parser. */
    if (!p || *p <= L' ') return;
    if (*p == L'"') {
        ++p;
        while (*p && *p != L'"') ++p;
        if (!*p || (p[1] && p[1] != L' ' && p[1] != L'\t')) return;
        ++p;
    } else {
        while (*p && *p != L' ' && *p != L'\t') {
            if (*p == L'"' || *p < L' ') return;
            ++p;
        }
    }
    int quoted = 0;
    unsigned slashes = 0;
    for (; *p; ++p) {
        if (*p < L' ' && *p != L'\t') return;
        if (*p == L'\\') { ++slashes; continue; }
        if (*p == L'"' && !(slashes & 1)) {
            if (p[1] == L'"') {
                /* An isolated empty argument is unambiguous. */
                if (quoted || (p[-1] != L' ' && p[-1] != L'\t') ||
                    (p[2] && p[2] != L' ' && p[2] != L'\t')) return;
                ++p;
            } else quoted = !quoted;
        }
        slashes = 0;
    }
    meo_arg_count = count - 1;
    meo_arg_wide = args + 1;
}
#define MEO_PROCESS_WIDE_START meo_arg_start
#else
/* Standalone emitted C and embedded test hosts have no Unicode CRT handoff.
   A Win32 command line fits in 32768 UTF-16 units including its terminator.
   Parsing removes quotes and replaces separators with terminators. Keep the
   immutable snapshot in zero-initialized storage, never a borrowed pointer.
   Empty arguments still consume two input units (quotes) plus a separator. */
static INIT_ONCE meo_arg_once = INIT_ONCE_STATIC_INIT;
static WCHAR meo_arg_text[32768];
static uint16_t meo_arg_offsets[16384];
static int meo_arg_count;
static BOOL CALLBACK meo_arg_initialize(PINIT_ONCE once, PVOID parameter, PVOID *context) {
    (void)once; (void)context;
    DWORD *error = (DWORD *)parameter;
    int count = 0;
    WCHAR **args = meo_arg_arguments(error, &count);
    if (!args) return FALSE;
    size_t used = 0;
    if ((size_t)(count - 1) > sizeof(meo_arg_offsets) / sizeof(*meo_arg_offsets))
        *error = ERROR_INVALID_DATA;
    for (int i = 1; !*error && i < count; ++i) {
        size_t length = (size_t)lstrlenW(args[i]) + 1;
        if (length > sizeof(meo_arg_text) / sizeof(*meo_arg_text) - used) {
            *error = ERROR_INVALID_DATA;
            break;
        }
        meo_arg_offsets[i - 1] = (uint16_t)used;
        memcpy(meo_arg_text + used, args[i], length * sizeof(WCHAR));
        used += length;
    }
    if (LocalFree(args) && !*error) *error = meo_arg_error_code();
    if (*error) return FALSE; /* A subsequent caller can retry. */
    meo_arg_count = count - 1;
    return TRUE;
}
#endif
// meo:end
#elif defined(__linux__) || (defined(__APPLE__) && defined(__ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__) && !defined(MEO_IOS_APP))
#define MEO_STD_PROCESS_POSIX 1
// meo:auto
static int meoHostArgc(void);
static char *const *meoHostArgv(void);
// meo:end
#endif

// meo:auto
/* Index -1 counts user arguments. Otherwise return bytes including NUL,
   zero for absence or a negative platform error. Never retain output. */
static int64_t meoProcessArgument(int64_t index, void *output, int64_t capacity) {
#ifdef _WIN32
    DWORD error = 0;
#ifdef MEO_WINDOWS_WMAIN
    WCHAR **owned = NULL;
    WCHAR **values = meo_arg_wide;
    int count = meo_arg_count;
    if (!values) {
        owned = meo_arg_arguments(&error, &count);
        if (!owned) return -(int64_t)error;
        values = owned + 1;
        --count;
    }
    int64_t result = 0;
    if (index == -1) result = count;
    else if (index >= 0 && index < count) {
        result = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, values[index], -1,
                                     output, (int)capacity, NULL, NULL);
        if (!result) error = meo_arg_error_code();
    }
    if (owned && LocalFree(owned) && !error) error = meo_arg_error_code();
    return error ? -(int64_t)error : result;
#else
    if (!InitOnceExecuteOnce(&meo_arg_once, meo_arg_initialize, &error, NULL))
        return -(int64_t)(error ? error : meo_arg_error_code());
    if (index == -1) return meo_arg_count;
    if (index < 0 || index >= meo_arg_count) return 0;
    int result = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
                                     meo_arg_text + meo_arg_offsets[index], -1,
                                     output, (int)capacity, NULL, NULL);
    return result ? result : -(int64_t)meo_arg_error_code();
#endif
#elif defined(MEO_STD_PROCESS_POSIX)
    int count = meoHostArgc();
    if (index == -1) return count > 0 ? count - 1 : 0;
    if (index < 0 || index >= count - 1) return 0;
    const char *arg = meoHostArgv()[index + 1];
    size_t size = strlen(arg) + 1;
    if (capacity && size <= (uint64_t)capacity) memcpy(output, arg, size);
    return (int64_t)size;
#else
    (void)index; (void)output; (void)capacity;
    return -4294967296LL;
#endif
}
// meo:end
// meo:auto
static int64_t meoProcessCount(void) {
    return meoProcessArgument(-1, NULL, 0);
}
// meo:end
// meo:auto
static int64_t meoProcessEncodingError(void) {
#ifdef _WIN32
    return ERROR_NO_UNICODE_TRANSLATION;
#else
    return EILSEQ;
#endif
}

// meo:end
// meo:auto
/* Child streams use package-owned storage. Host callbacks carry no managed
   references and are only used for exhaustion and cleanup diagnostics. */
#include <stdlib.h>
#include <limits.h>
#include <stdio.h>
static void meoHostAllocationFailure(void);
static void meoHostReleaseError(const char *, int64_t);
typedef struct { const char *bytes; size_t length; } MeoChildArg;
typedef struct { unsigned char *bytes; size_t length; } MeoChildBytes;
#if defined(MEO_STD_PROCESS_POSIX)
#define MEO_CHILD_POSIX 1
#endif
enum { MEO_CHILD_REAP_MS = 250 };
typedef struct MeoProcessResult {
    const char *operation;
    int64_t code, count;
    int present;
} MeoProcessResult;

#ifdef _WIN32
#include <windows.h>
#include <wchar.h>
#ifndef WC_ERR_INVALID_CHARS
#define WC_ERR_INVALID_CHARS 0x80
#endif
static DWORD meo_process_error_code(void) {
    DWORD code = GetLastError(); return code ? code : ERROR_GEN_FAILURE;
}
#ifndef PIPE_REJECT_REMOTE_CLIENTS
#define PIPE_REJECT_REMOTE_CLIENTS 0x8
#endif
static int meo_process_command_push(WCHAR *command, size_t *length, WCHAR value) {
    if (*length >= 32766) return 0;
    command[(*length)++] = value; return 1;
}
static WCHAR *meo_process_command_line(const MeoChildArg *arguments, size_t count, MeoProcessResult *result) {
    size_t units = 0, longest = 0, capacity, length = 0;
    if (!count || count > 10922 || !arguments[0].length || arguments[0].length > INT_MAX ||
        memchr(arguments[0].bytes, '"', arguments[0].length)) {
        result->operation = "arguments"; result->code = ERROR_INVALID_PARAMETER; return NULL;
    }
    for (size_t i = 0; i < count; ++i) {
        MeoChildArg text = arguments[i];
        if (text.length > INT_MAX || (text.length && memchr(text.bytes, 0, text.length))) {
            result->operation = "arguments"; result->code = ERROR_INVALID_PARAMETER; return NULL;
        }
        int wide = text.length ? MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.bytes,
                                                    (int)text.length, NULL, 0) : 0;
        if (text.length && !wide) {
            result->operation = "encoding"; result->code = meo_process_error_code(); return NULL;
        }
        if ((size_t)wide > 32766 - units) {
            result->operation = "arguments"; result->code = ERROR_FILENAME_EXCED_RANGE; return NULL;
        }
        units += (size_t)wide;
        if ((size_t)wide > longest) longest = (size_t)wide;
    }
    capacity = units * 2 + count * 3 + 1;
    if (capacity > 32767) capacity = 32767;
    WCHAR *command = malloc((capacity + longest) * sizeof(*command));
    if (!command) meoHostAllocationFailure();
    WCHAR *wide = command + capacity;
    for (size_t i = 0; i < count; ++i) {
        MeoChildArg text = arguments[i];
        int n = text.length ? MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.bytes,
                                                 (int)text.length, wide, (int)longest) : 0;
        if (text.length && !n) {
            result->operation = "encoding"; result->code = meo_process_error_code(); free(command); return NULL;
        }
        if (i && !meo_process_command_push(command, &length, L' ')) goto too_long;
        if (!meo_process_command_push(command, &length, L'"')) goto too_long;
        for (int j = 0; j < n;) {
            int slashes = 0;
            while (j < n && wide[j] == L'\\') { ++slashes; ++j; }
            int copies = slashes;
            if (i && (j == n || wide[j] == L'"')) copies = slashes * 2 + (j < n);
            while (copies--) if (!meo_process_command_push(command, &length, L'\\')) goto too_long;
            if (j < n && !meo_process_command_push(command, &length, wide[j++])) goto too_long;
        }
        if (!meo_process_command_push(command, &length, L'"')) goto too_long;
    }
    command[length] = 0; return command;
too_long:
    free(command); result->operation = "arguments"; result->code = ERROR_FILENAME_EXCED_RANGE; return NULL;
}
typedef struct MeoChildPipe {
    HANDLE parent, child, connect_event;
    int direction;
    HANDLE io_event;
    OVERLAPPED operation;
    unsigned char buffer[4096];
    size_t length, position;
    DWORD error;
    int state;
} MeoChildPipe;
typedef int (WINAPI *MeoCancelIo)(HANDLE, LPOVERLAPPED);
typedef uint64_t (WINAPI *MeoTickCount64)(void);
typedef int (WINAPI *MeoAttributeInit)(void *, DWORD, DWORD, SIZE_T *);
typedef int (WINAPI *MeoAttributeUpdate)(void *, DWORD, DWORD_PTR, void *, SIZE_T, void *, SIZE_T *);
typedef void (WINAPI *MeoAttributeDelete)(void *);
typedef struct MeoStartupInfoEx { STARTUPINFOW startup; void *attributes; } MeoStartupInfoEx;
typedef struct MeoChildProcess {
    struct MeoChildWatch *watches;
    MeoChildArg *launch_arguments;
    WCHAR *launch_cwd, *launch_env;
    HANDLE process, thread, job;
    WCHAR *application, *command, *search_path, *resolved_application;
    MeoChildPipe pipes[3];
    void *attributes;
    MeoAttributeDelete delete_attributes;
    int attributes_initialized;
    PTP_WAIT cleanup_wait;
    MeoCancelIo cancel_io;
    MeoTickCount64 tick_count;
} MeoChildProcess;
static void meo_child_stream_cleanup(MeoChildProcess *child, DWORD start);
static void CALLBACK meo_child_drain(PTP_CALLBACK_INSTANCE instance, void *context,
                                    PTP_WAIT wait, TP_WAIT_RESULT result);
typedef LONG (WINAPI *MeoProcessRandom)(void *, unsigned char *, unsigned long, unsigned long);
typedef int (WINAPI *MeoProcessSecurity)(LPCWSTR, DWORD, PSECURITY_DESCRIPTOR *, PULONG);
static PSECURITY_DESCRIPTOR meo_child_pipe_security(MeoProcessResult *result) {
    PSECURITY_DESCRIPTOR descriptor = NULL;
    HMODULE library = LoadLibraryExW(L"advapi32.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!library) { result->operation = "pipeSecurity"; result->code = meo_process_error_code(); return NULL; }
    MeoProcessSecurity convert = (MeoProcessSecurity)GetProcAddress(library, "ConvertStringSecurityDescriptorToSecurityDescriptorW");
    if (!convert || !convert(L"D:P(A;;GA;;;OW)(A;;GA;;;SY)", 1, &descriptor, NULL)) {
        result->operation = "pipeSecurity"; result->code = meo_process_error_code();
    }
    if (!result->operation && !descriptor) { result->operation = "pipeSecurity"; result->code = ERROR_INVALID_DATA; }
    if (!FreeLibrary(library)) {
        DWORD code = meo_process_error_code();
        if (!result->operation) { result->operation = "pipeSecurity"; result->code = code; }
        else meoHostReleaseError("MEO child cleanup: security library close failed (code ", (unsigned long)code);
    }
    if (result->operation && descriptor) {
        if (LocalFree(descriptor))
            meoHostReleaseError("MEO child cleanup: security descriptor free failed (code ", (unsigned long)meo_process_error_code());
        return NULL;
    }
    return descriptor;
}
static MeoProcessResult meo_child_pipe_create(MeoChildPipe *pipe, int input) {
    MeoProcessResult result = {0}; unsigned char random[16];
    if (pipe->parent || pipe->child || pipe->connect_event || (input != 0 && input != 1)) {
        result.operation = "pipe"; result.code = ERROR_INVALID_PARAMETER; return result;
    }
    HMODULE library = LoadLibraryExW(L"bcrypt.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!library) { result.operation = "random"; result.code = meo_process_error_code(); return result; }
    MeoProcessRandom generate = (MeoProcessRandom)GetProcAddress(library, "BCryptGenRandom");
    if (!generate) { result.operation = "random"; result.code = meo_process_error_code(); }
    else {
        LONG status = generate(NULL, random, sizeof(random), 2);
        if (status < 0) { result.operation = "random"; result.code = (uint32_t)status; }
    }
    if (!FreeLibrary(library)) {
        DWORD code = meo_process_error_code();
        if (!result.operation) { result.operation = "random"; result.code = code; }
        else meoHostReleaseError("MEO child cleanup: random library close failed (code ", (unsigned long)code);
    }
    if (result.operation) return result;
    const WCHAR prefix[] = L"\\\\.\\pipe\\meo-";
    const WCHAR digits[] = L"0123456789abcdef";
    WCHAR name[sizeof(prefix) / sizeof(prefix[0]) + 32]; size_t position = 0;
    for (size_t i = 0; prefix[i]; ++i) name[position++] = prefix[i];
    for (size_t i = 0; i < sizeof(random); ++i) {
        name[position++] = digits[random[i] >> 4]; name[position++] = digits[random[i] & 15];
    }
    name[position] = 0;
    PSECURITY_DESCRIPTOR descriptor = meo_child_pipe_security(&result);
    if (!descriptor) return result;
    SECURITY_ATTRIBUTES server_security = {sizeof(server_security), descriptor, FALSE};
    HANDLE server = CreateNamedPipeW(name, (input ? PIPE_ACCESS_OUTBOUND : PIPE_ACCESS_INBOUND) |
                                     FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
                                     PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
                                     1, 4096, 4096, 0, &server_security);
    if (server == INVALID_HANDLE_VALUE) { result.operation = "pipe"; result.code = meo_process_error_code(); }
    else pipe->parent = server;
    if (LocalFree(descriptor)) {
        DWORD code = meo_process_error_code();
        if (!result.operation) { result.operation = "pipeSecurity"; result.code = code; }
        else meoHostReleaseError("MEO child cleanup: security descriptor free failed (code ", (unsigned long)code);
    }
    if (result.operation) return result;
    SECURITY_ATTRIBUTES security = {sizeof(security), NULL, TRUE};
    HANDLE client = CreateFileW(name, input ? GENERIC_READ : GENERIC_WRITE, 0, &security,
                                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (client == INVALID_HANDLE_VALUE) {
        result.operation = "pipe"; result.code = meo_process_error_code(); return result;
    }
    pipe->child = client;
    pipe->connect_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!pipe->connect_event) {
        result.operation = "pipe"; result.code = meo_process_error_code(); return result;
    }
    OVERLAPPED connect = {0}; connect.hEvent = pipe->connect_event;
    if (!ConnectNamedPipe(server, &connect)) {
        DWORD code = meo_process_error_code();
        if (code == ERROR_IO_PENDING) {
            DWORD transferred = 0;
            if (!GetOverlappedResult(server, &connect, &transferred, TRUE)) code = meo_process_error_code();
            else code = 0;
        }
        if (code && code != ERROR_PIPE_CONNECTED) {
            result.operation = "pipe"; result.code = code; return result;
        }
    }
    HANDLE event = pipe->connect_event; pipe->connect_event = NULL;
    if (!CloseHandle(event)) { result.operation = "close"; result.code = meo_process_error_code(); }
    if (!result.operation) pipe->direction = input ? 1 : 2;
    return result;
}
static void meo_child_pipe_release(MeoChildPipe *pipe) {
    HANDLE handles[] = {pipe->connect_event, pipe->child, pipe->parent};
    for (size_t i = 0; i < 3; ++i)
        if (handles[i] && !CloseHandle(handles[i]))
            meoHostReleaseError("MEO child cleanup: pipe close failed (code ", (unsigned long)meo_process_error_code());
}
static void meo_child_release(void *object) {
    MeoChildProcess *child = (MeoChildProcess *)object;
    free(child->application); free(child->command); free(child->search_path); free(child->resolved_application);
    free(child->launch_arguments);
    free(child->launch_cwd); free(child->launch_env);
    if (child->attributes_initialized) child->delete_attributes(child->attributes);
    free(child->attributes);
    DWORD start = GetTickCount();
    if (child->process) {
        DWORD state = WaitForSingleObject(child->process, 0);
        if (state != WAIT_OBJECT_0) {
            if (state == WAIT_FAILED)
                meoHostReleaseError("MEO child cleanup: wait failed (code ", (unsigned long)meo_process_error_code());
            if (TerminateProcess(child->process, 1)) {
                DWORD wait = WaitForSingleObject(child->process, MEO_CHILD_REAP_MS);
                if (wait != WAIT_OBJECT_0)
                    meoHostReleaseError("MEO child cleanup: termination wait failed (code ",
                                        wait == WAIT_TIMEOUT ? ERROR_TIMEOUT : meo_process_error_code());
            } else {
                DWORD code = meo_process_error_code();
                /* An exiting process can reject termination before its handle is signaled. */
                DWORD state = WaitForSingleObject(child->process, code == ERROR_ACCESS_DENIED ? MEO_CHILD_REAP_MS : 0);
                if (state == WAIT_FAILED)
                    meoHostReleaseError("MEO child cleanup: exit confirmation wait failed (code ", (unsigned long)meo_process_error_code());
                if (state != WAIT_OBJECT_0)
                    meoHostReleaseError("MEO child cleanup: termination failed (code ", (unsigned long)code);
            }
        }
    }
    /* The last job handle also covers descendants of an exited leader. */
    if (child->job && !CloseHandle(child->job))
        meoHostReleaseError("MEO child cleanup: job close failed (code ", meo_process_error_code());
    if (child->thread && !CloseHandle(child->thread))
        meoHostReleaseError("MEO child cleanup: thread close failed (code ", (unsigned long)meo_process_error_code());
    if (child->process && !CloseHandle(child->process))
        meoHostReleaseError("MEO child cleanup: process close failed (code ", (unsigned long)meo_process_error_code());
    meo_child_stream_cleanup(child, start);
}
static int meo_child_resolve_name(MeoChildProcess *child, MeoProcessResult *result) {
    SetLastError(ERROR_SUCCESS);
    DWORD capacity = GetEnvironmentVariableW(L"PATH", NULL, 0);
    if (!capacity) {
        DWORD code = GetLastError(); result->operation = "path";
        result->code = !code || code == ERROR_ENVVAR_NOT_FOUND ? ERROR_FILE_NOT_FOUND : code; return 0;
    }
    for (int attempt = 0; attempt < 4; ++attempt) {
        child->search_path = malloc((size_t)capacity * sizeof(WCHAR));
        if (!child->search_path) meoHostAllocationFailure();
        SetLastError(ERROR_SUCCESS);
        DWORD length = GetEnvironmentVariableW(L"PATH", child->search_path, capacity);
        if (!length) {
            DWORD code = GetLastError(); result->operation = "path";
            result->code = !code || code == ERROR_ENVVAR_NOT_FOUND ? ERROR_FILE_NOT_FOUND : code; return 0;
        }
        if (length < capacity) break;
        free(child->search_path); child->search_path = NULL; capacity = length;
    }
    if (!child->search_path) { result->operation = "path"; result->code = ERROR_RETRY; return 0; }
    DWORD size = SearchPathW(child->search_path, child->application, L".exe", 0, NULL, NULL);
    if (!size) { result->operation = "path"; result->code = meo_process_error_code(); return 0; }
    child->resolved_application = malloc((size_t)size * sizeof(WCHAR));
    if (!child->resolved_application) meoHostAllocationFailure();
    DWORD length = SearchPathW(child->search_path, child->application, L".exe", size, child->resolved_application, NULL);
    if (!length || length >= size) {
        result->operation = "path"; result->code = length ? ERROR_INSUFFICIENT_BUFFER : meo_process_error_code(); return 0;
    }
    return 1;
}
static MeoProcessResult meo_child_start(MeoChildProcess *child, const MeoChildArg *arguments, size_t count) {
    MeoProcessResult result = {0};
    if (child->process || child->thread || child->job || child->application || child->command) {
        result.operation = "start"; result.code = ERROR_INVALID_PARAMETER; return result;
    }
    child->command = meo_process_command_line(arguments, count, &result);
    if (!child->command) return result;
    MeoChildArg executable = arguments[0];
    int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, executable.bytes,
                                     (int)executable.length, NULL, 0);
    if (!length) { result.operation = "encoding"; result.code = meo_process_error_code(); goto done; }
    child->application = malloc(((size_t)length + 1) * sizeof(*child->application));
    if (!child->application) meoHostAllocationFailure();
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, executable.bytes,
                             (int)executable.length, child->application, length)) {
        result.operation = "encoding"; result.code = meo_process_error_code(); goto done;
    }
    child->application[length] = 0;
    int absolute = (length >= 3 && child->application[1] == L':' &&
          (child->application[2] == L'\\' || child->application[2] == L'/')) ||
          (length >= 2 && child->application[0] == L'\\' && child->application[1] == L'\\');
    if (!absolute) {
        if (wcschr(child->application, L'\\') || wcschr(child->application, L'/') || wcschr(child->application, L':')) {
            result.operation = "path"; result.code = ERROR_INVALID_NAME; goto done;
        }
        if (!meo_child_resolve_name(child, &result)) goto done;
    }
    MeoStartupInfoEx startup = {0}; PROCESS_INFORMATION info = {0};
    int redirected = child->pipes[0].parent || child->pipes[1].parent || child->pipes[2].parent;
    HANDLE inherited[3] = {NULL, NULL, NULL};
    DWORD flags = 0;
    startup.startup.cb = sizeof(startup.startup);
    if (redirected) {
        for (size_t i = 0; i < 3; ++i) {
            if (!child->pipes[i].parent || !child->pipes[i].child || child->pipes[i].connect_event ||
                child->pipes[i].direction != (i == 0 ? 1 : 2)) {
                result.operation = "pipe"; result.code = ERROR_INVALID_PARAMETER; goto done;
            }
            inherited[i] = child->pipes[i].child;
        }
        HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
        MeoAttributeInit init = kernel ? (MeoAttributeInit)GetProcAddress(kernel, "InitializeProcThreadAttributeList") : NULL;
        MeoAttributeUpdate update = kernel ? (MeoAttributeUpdate)GetProcAddress(kernel, "UpdateProcThreadAttribute") : NULL;
        child->delete_attributes = kernel ? (MeoAttributeDelete)GetProcAddress(kernel, "DeleteProcThreadAttributeList") : NULL;
        if (!init || !update || !child->delete_attributes) {
            result.operation = "platform"; result.code = meo_process_error_code(); goto done;
        }
        SIZE_T size = 0;
        int sized = init(NULL, 1, 0, &size);
        if ((!sized && GetLastError() != ERROR_INSUFFICIENT_BUFFER) || !size) {
            result.operation = "start"; result.code = meo_process_error_code(); goto done;
        }
        child->attributes = malloc(size);
        if (!child->attributes) meoHostAllocationFailure();
        if (!init(child->attributes, 1, 0, &size)) {
            result.operation = "start"; result.code = meo_process_error_code(); goto done;
        }
        child->attributes_initialized = 1;
        if (!update(child->attributes, 0, (DWORD_PTR)0x20002, inherited, sizeof(inherited), NULL, NULL)) {
            result.operation = "start"; result.code = meo_process_error_code(); goto done;
        }
        startup.attributes = child->attributes;
        startup.startup.cb = sizeof(startup);
        startup.startup.dwFlags = STARTF_USESTDHANDLES;
        startup.startup.hStdInput = inherited[0]; startup.startup.hStdOutput = inherited[1];
        startup.startup.hStdError = inherited[2];
        flags = 0x00080000;
    }
    if (redirected) {
        child->cleanup_wait = CreateThreadpoolWait(meo_child_drain, child, NULL);
        if (!child->cleanup_wait) {
            result.operation = "start"; result.code = meo_process_error_code(); goto done;
        }
    }
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {0};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    child->job = CreateJobObjectW(NULL, NULL);
    if (!child->job || !SetInformationJobObject(child->job, JobObjectExtendedLimitInformation,
                                                 &limits, sizeof limits)) {
        result.operation = "start"; result.code = meo_process_error_code(); goto done;
    }
    /* No user code can run before the child belongs to the private job. */
    if (!CreateProcessW(child->resolved_application ? child->resolved_application : child->application,
                        child->command, NULL, NULL, redirected, flags | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT,
                        child->launch_env, child->launch_cwd, &startup.startup, &info)) {
        result.operation = "start"; result.code = meo_process_error_code(); goto done;
    }
    child->process = info.hProcess; child->thread = info.hThread;
    if (!AssignProcessToJobObject(child->job, child->process) || ResumeThread(child->thread) == (DWORD)-1) {
        result.operation = "start"; result.code = meo_process_error_code(); goto done;
    }
    if (redirected) for (size_t i = 0; i < 3; ++i) {
        HANDLE handle = child->pipes[i].child; child->pipes[i].child = NULL;
        if (!CloseHandle(handle)) {
            DWORD code = meo_process_error_code();
            if (!result.operation) { result.operation = "close"; result.code = code; }
            else meoHostReleaseError("MEO child cleanup: pipe close failed (code ", (unsigned long)code);
        }
    }
done:
    if (child->attributes_initialized) child->delete_attributes(child->attributes);
    child->attributes_initialized = 0;
    free(child->attributes); child->attributes = NULL;
    free(child->application); child->application = NULL;
    free(child->command); child->command = NULL;
    free(child->search_path); child->search_path = NULL;
    free(child->resolved_application); child->resolved_application = NULL;
    return result;
}
#elif defined(MEO_CHILD_POSIX)
#include <fcntl.h>
#include <poll.h>
#ifdef __APPLE__
#include <sys/event.h>
#else
#include <sys/syscall.h>
#endif
#include <signal.h>
#include <pthread.h>
#include <spawn.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
typedef struct MeoChildProcess {
    struct MeoChildWatch *watches;
    MeoChildArg *launch_arguments;
    char *launch_cwd;
    char **launch_env;
    pid_t pid;
    struct MeoReapSlot *reap;
    int fds[6];
    int exited, status, exit_fd_plus_one;
    char **arguments;
    char *argument_bytes;
} MeoChildProcess;
#else
typedef struct MeoChildProcess { int unused; } MeoChildProcess;
static void meo_child_release(void *child) { (void)child; }
#endif

#ifdef _WIN32
enum { MEO_CHILD_IDLE, MEO_CHILD_PENDING, MEO_CHILD_READY, MEO_CHILD_EOF, MEO_CHILD_ERROR };
enum { MEO_CHILD_STDOUT = 1, MEO_CHILD_STDERR = 2, MEO_CHILD_STDIN = 4, MEO_CHILD_EXIT = 8 };
static MeoProcessResult meo_child_stream_start(MeoChildProcess *child, MeoChildArg *values, size_t count) {
    MeoProcessResult result = {0};
    for (size_t i = 0; i < 3; ++i) {
        result = meo_child_pipe_create(&child->pipes[i], i == 0);
        if (result.operation) return result;
    }
    return meo_child_start(child, values, count);
}
static MeoProcessResult meo_child_stream_error(const char *operation, DWORD code) {
    MeoProcessResult result = {0}; result.operation = operation; result.code = code; return result;
}
static MeoProcessResult meo_child_stream_init(MeoChildProcess *child) {
    if (!child->process) return meo_child_stream_error("stream", ERROR_INVALID_HANDLE);
    for (size_t i = 0; i < 3; ++i)
        if ((!child->pipes[i].parent && !(i == 0 && child->pipes[i].state == MEO_CHILD_EOF)) ||
            child->pipes[i].direction != (i == 0 ? 1 : 2) || child->pipes[i].child)
            return meo_child_stream_error("stream", ERROR_INVALID_HANDLE);
    if (!child->cancel_io || !child->tick_count) {
        HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
        if (!kernel) return meo_child_stream_error("platform", meo_process_error_code());
        child->cancel_io = (MeoCancelIo)GetProcAddress(kernel, "CancelIoEx");
        if (!child->cancel_io) return meo_child_stream_error("platform", meo_process_error_code());
        child->tick_count = (MeoTickCount64)GetProcAddress(kernel, "GetTickCount64");
        if (!child->tick_count) return meo_child_stream_error("platform", meo_process_error_code());
    }
    for (size_t i = 0; i < 3; ++i) {
        if (!child->pipes[i].io_event) {
            child->pipes[i].io_event = CreateEventW(NULL, TRUE, FALSE, NULL);
            if (!child->pipes[i].io_event) return meo_child_stream_error("stream", meo_process_error_code());
        }
    }
    return (MeoProcessResult){0};
}
static void meo_child_stream_failure(MeoChildPipe *pipe, DWORD code) {
    if (pipe->direction == 2 && (code == ERROR_BROKEN_PIPE || code == ERROR_PIPE_NOT_CONNECTED))
        pipe->state = MEO_CHILD_EOF;
    else { pipe->state = MEO_CHILD_ERROR; pipe->error = code ? code : ERROR_GEN_FAILURE; }
}
static void meo_child_stream_complete(MeoChildPipe *pipe) {
    if (pipe->state != MEO_CHILD_PENDING) return;
    DWORD count = 0;
    if (!GetOverlappedResult(pipe->parent, &pipe->operation, &count, FALSE)) {
        DWORD code = meo_process_error_code();
        if (code != ERROR_IO_INCOMPLETE) meo_child_stream_failure(pipe, code);
        return;
    }
    if (pipe->direction == 2) {
        if (count > sizeof(pipe->buffer)) { meo_child_stream_failure(pipe, ERROR_INVALID_DATA); return; }
        pipe->length = count; pipe->position = 0; pipe->state = MEO_CHILD_READY;
    } else {
        if (!count || count > pipe->length - pipe->position) {
            meo_child_stream_failure(pipe, ERROR_WRITE_FAULT); return;
        }
        pipe->position += count;
        pipe->state = MEO_CHILD_IDLE;
        if (pipe->position == pipe->length) pipe->length = pipe->position = 0;
    }
}
static void meo_child_stream_submit(MeoChildPipe *pipe) {
    if (!ResetEvent(pipe->io_event)) { meo_child_stream_failure(pipe, meo_process_error_code()); return; }
    memset(&pipe->operation, 0, sizeof(pipe->operation)); pipe->operation.hEvent = pipe->io_event;
    int ok = pipe->direction == 2 ?
        ReadFile(pipe->parent, pipe->buffer, sizeof(pipe->buffer), NULL, &pipe->operation) :
        WriteFile(pipe->parent, pipe->buffer + pipe->position, (DWORD)(pipe->length - pipe->position), NULL, &pipe->operation);
    if (!ok) {
        DWORD code = meo_process_error_code();
        if (code != ERROR_IO_PENDING) { meo_child_stream_failure(pipe, code); return; }
    }
    pipe->state = MEO_CHILD_PENDING; meo_child_stream_complete(pipe);
}
static MeoProcessResult meo_child_stream_pump(MeoChildProcess *child) {
    MeoProcessResult result = meo_child_stream_init(child);
    if (result.operation) return result;
    for (size_t i = 0; i < 3; ++i) {
        MeoChildPipe *pipe = &child->pipes[i];
        meo_child_stream_complete(pipe);
        while (pipe->state == MEO_CHILD_IDLE && pipe->parent &&
               (i != 0 || pipe->position < pipe->length))
            meo_child_stream_submit(pipe);
    }
    return result;
}
static MeoProcessResult meo_child_stream_write(MeoChildProcess *child, MeoChildBytes *buffer,
                                              int64_t offset, int64_t length) {
    if (offset < 0 || length <= 0 || (uint64_t)offset > buffer->length ||
        (uint64_t)length > buffer->length - (size_t)offset)
        return meo_child_stream_error("range", ERROR_INVALID_PARAMETER);
    MeoProcessResult result = meo_child_stream_pump(child);
    if (result.operation) return result;
    MeoChildPipe *pipe = &child->pipes[0];
    if (pipe->state == MEO_CHILD_ERROR) return meo_child_stream_error("write", pipe->error);
    if (!pipe->parent || pipe->state == MEO_CHILD_EOF)
        return meo_child_stream_error("write", ERROR_BROKEN_PIPE);
    if (pipe->state != MEO_CHILD_IDLE || pipe->length) return result;
    size_t count = (uint64_t)length > sizeof(pipe->buffer) ? sizeof(pipe->buffer) : (size_t)length;
    memcpy(pipe->buffer, buffer->bytes + (size_t)offset, count);
    pipe->position = 0; pipe->length = count;
    result = meo_child_stream_pump(child);
    if (!result.operation && pipe->state == MEO_CHILD_ERROR) return meo_child_stream_error("write", pipe->error);
    if (!result.operation) result.count = (int64_t)count;
    return result;
}
static MeoProcessResult meo_child_stream_read(MeoChildProcess *child, int stream, MeoChildBytes *buffer,
                                             int64_t offset, int64_t length) {
    if ((stream != 1 && stream != 2) || offset < 0 || length <= 0 ||
        (uint64_t)offset > buffer->length || (uint64_t)length > buffer->length - (size_t)offset)
        return meo_child_stream_error("range", ERROR_INVALID_PARAMETER);
    MeoProcessResult result = meo_child_stream_pump(child);
    if (result.operation) return result;
    MeoChildPipe *pipe = &child->pipes[stream];
    if (pipe->state == MEO_CHILD_ERROR) return meo_child_stream_error("read", pipe->error);
    if (pipe->state == MEO_CHILD_EOF) { result.present = 1; return result; }
    if (pipe->state != MEO_CHILD_READY) return result;
    size_t available = pipe->length - pipe->position;
    size_t count = (uint64_t)length < available ? (size_t)length : available;
    if (count) memcpy(buffer->bytes + (size_t)offset, pipe->buffer + pipe->position, count);
    pipe->position += count; result.count = (int64_t)count;
    if (pipe->position == pipe->length) {
        pipe->position = pipe->length = 0; pipe->state = MEO_CHILD_IDLE;
    }
    return result;
}
static MeoProcessResult meo_child_stream_close_input(MeoChildProcess *child) {
    MeoProcessResult result = meo_child_stream_pump(child);
    if (result.operation) return result;
    MeoChildPipe *pipe = &child->pipes[0];
    if (!pipe->parent) return result;
    if (pipe->state == MEO_CHILD_ERROR) return meo_child_stream_error("write", pipe->error);
    if (pipe->state != MEO_CHILD_IDLE || pipe->length)
        return meo_child_stream_error("write", ERROR_BUSY);
    HANDLE handle = pipe->parent;
    pipe->parent = NULL; pipe->state = MEO_CHILD_EOF;
    if (!CloseHandle(handle)) return meo_child_stream_error("close", meo_process_error_code());
    return result;
}
static MeoProcessResult meo_child_stream_try_close(MeoChildProcess *child) {
    MeoProcessResult result = meo_child_stream_close_input(child);
    if (result.operation && result.code == ERROR_BUSY && !strcmp(result.operation, "write"))
        return (MeoProcessResult){0};
    if (!result.operation) result.count = 1;
    return result;
}
static MeoProcessResult meo_child_stream_exit(MeoChildProcess *child) {
    MeoProcessResult result = {0};
    DWORD state = WaitForSingleObject(child->process, 0);
    if (state == WAIT_TIMEOUT) return result;
    if (state != WAIT_OBJECT_0) return meo_child_stream_error("wait", meo_process_error_code());
    DWORD code = 0;
    if (!GetExitCodeProcess(child->process, &code)) return meo_child_stream_error("wait", meo_process_error_code());
    result.present = 1; result.count = (int64_t)code; return result;
}
/* Pump pending writes even when the caller only wants a reply. Only
   requested interests are returned by the subsequent readiness check. */
static DWORD meo_child_events(MeoChildProcess *child, int interests, HANDLE *events) {
    DWORD count = 0;
    for (size_t i = 0; i < 3; ++i)
        if (child->pipes[i].state == MEO_CHILD_PENDING) events[count++] = child->pipes[i].io_event;
    if (interests & MEO_CHILD_EXIT) events[count++] = child->process;
    return count;
}
static MeoProcessResult meo_child_stream_wait(MeoChildProcess *child, int interests, int64_t timeout) {
    if (!interests || (interests & ~15) || timeout < -1 || (timeout != -1 && (uint64_t)timeout > UINT32_MAX - 1u))
        return meo_child_stream_error("range", ERROR_INVALID_PARAMETER);
    MeoProcessResult result = meo_child_stream_init(child);
    if (result.operation) return result;
    uint64_t start = child->tick_count();
    for (;;) {
        result = meo_child_stream_pump(child);
        if (result.operation) return result;
        for (size_t i = 0; i < 3; ++i) {
            int interest = i == 0 ? MEO_CHILD_STDIN : i == 1 ? MEO_CHILD_STDOUT : MEO_CHILD_STDERR;
            if ((interests & interest) && child->pipes[i].state == MEO_CHILD_ERROR)
                return meo_child_stream_error(i == 0 ? "write" : "read", child->pipes[i].error);
        }
        if ((interests & MEO_CHILD_STDIN) && !child->pipes[0].parent)
            return meo_child_stream_error("write", ERROR_BROKEN_PIPE);
        int ready = 0;
        if ((interests & MEO_CHILD_STDIN) && child->pipes[0].parent &&
            child->pipes[0].state == MEO_CHILD_IDLE && !child->pipes[0].length) ready |= MEO_CHILD_STDIN;
        if ((interests & MEO_CHILD_STDOUT) && (child->pipes[1].state == MEO_CHILD_READY || child->pipes[1].state == MEO_CHILD_EOF)) ready |= MEO_CHILD_STDOUT;
        if ((interests & MEO_CHILD_STDERR) && (child->pipes[2].state == MEO_CHILD_READY || child->pipes[2].state == MEO_CHILD_EOF)) ready |= MEO_CHILD_STDERR;
        if (interests & MEO_CHILD_EXIT) {
            DWORD state = WaitForSingleObject(child->process, 0);
            if (state == WAIT_OBJECT_0) ready |= MEO_CHILD_EXIT;
            else if (state != WAIT_TIMEOUT) return meo_child_stream_error("wait", meo_process_error_code());
        }
        if (ready) { result.count = ready; return result; }
        DWORD delay = INFINITE;
        if (timeout >= 0) {
            uint64_t elapsed = child->tick_count() - start;
            if (elapsed >= (uint64_t)timeout) return result;
            delay = (DWORD)((uint64_t)timeout - elapsed);
        }
        HANDLE events[4];
        DWORD count = meo_child_events(child, interests, events);
        if (!count) return meo_child_stream_error("wait", ERROR_INVALID_PARAMETER);
        DWORD state = WaitForMultipleObjects(count, events, FALSE, delay);
        if (state == WAIT_TIMEOUT) return result;
        if (state < WAIT_OBJECT_0 || state >= WAIT_OBJECT_0 + count)
            return meo_child_stream_error("wait", meo_process_error_code());
    }
}
/* After handoff, only the callback owns the native pipe storage. A
   one-shot wait can be rearmed for the next unfinished operation. */
static void meo_child_finish_io(MeoChildProcess *child, DWORD start, int deferred) {
    for (size_t i = 0; i < 3; ++i) {
        MeoChildPipe *pipe = &child->pipes[i];
        if (pipe->state != MEO_CHILD_PENDING) continue;
        DWORD elapsed = GetTickCount() - start;
        DWORD remaining = deferred || elapsed >= MEO_CHILD_REAP_MS ? 0 : MEO_CHILD_REAP_MS - elapsed;
        DWORD state = WaitForSingleObject(pipe->io_event, remaining);
        if (state == WAIT_FAILED)
            meoHostReleaseError("MEO child cleanup: I/O wait failed (code ", meo_process_error_code());
        if (state == WAIT_OBJECT_0) {
            meo_child_stream_complete(pipe);
            if (pipe->state == MEO_CHILD_ERROR && pipe->error != ERROR_OPERATION_ABORTED &&
                pipe->error != ERROR_BROKEN_PIPE && pipe->error != ERROR_PIPE_NOT_CONNECTED)
                meoHostReleaseError("MEO child cleanup: I/O completion failed (code ", pipe->error);
        }
        if (pipe->state == MEO_CHILD_PENDING) {
            SetThreadpoolWait(child->cleanup_wait, pipe->io_event, NULL);
            return;
        }
    }
    if (child->cleanup_wait) CloseThreadpoolWait(child->cleanup_wait);
    for (size_t i = 0; i < 3; ++i) {
        MeoChildPipe *pipe = &child->pipes[i];
        if (pipe->io_event && !CloseHandle(pipe->io_event))
            meoHostReleaseError("MEO child cleanup: I/O event close failed (code ", meo_process_error_code());
        meo_child_pipe_release(pipe);
    }
    free(child);
}
static void CALLBACK meo_child_drain(PTP_CALLBACK_INSTANCE instance, void *context,
                                    PTP_WAIT wait, TP_WAIT_RESULT result) {
    (void)instance; (void)wait; (void)result;
    meo_child_finish_io(context, 0, 1);
}
static void meo_child_stream_cleanup(MeoChildProcess *child, DWORD start) {
    /* Request cancellation on every pipe before waiting on any one. */
    for (size_t i = 0; i < 3; ++i) {
        MeoChildPipe *pipe = &child->pipes[i];
        if (pipe->state == MEO_CHILD_PENDING && !child->cancel_io(pipe->parent, &pipe->operation)) {
            DWORD code = meo_process_error_code();
            if (code != ERROR_NOT_FOUND)
                meoHostReleaseError("MEO child cleanup: cancellation failed (code ", code);
        }
    }
    meo_child_finish_io(child, start, 0);
}
#endif

#ifdef MEO_CHILD_POSIX
#ifdef __APPLE__
#include <crt_externs.h>
#include <paths.h>
#else
extern char **environ;
extern int pipe2(int [2], int);
extern long syscall(long, ...);
#ifdef __ANDROID__
#include <linux/close_range.h>
#include <paths.h>
#else
extern int posix_spawn_file_actions_addchdir_np(posix_spawn_file_actions_t *, const char *) __attribute__((weak));
extern int posix_spawn_file_actions_addclosefrom_np(posix_spawn_file_actions_t *, int) __attribute__((weak));
#endif
#endif
enum { MEO_CHILD_STDOUT = 1, MEO_CHILD_STDERR = 2, MEO_CHILD_STDIN = 4, MEO_CHILD_EXIT = 8 };
static MeoProcessResult meo_child_error(const char *operation, int code) {
    MeoProcessResult result = {0}; result.operation = operation; result.code = code; return result;
}
static int meo_child_close(int *slot) {
    int fd = *slot; *slot = -1;
    if (fd < 0 || !close(fd)) return 0;
    return errno;
}
/* Observe without consuming the leader. Its wait status reserves the
   group ID until the owner drops, even after repeated exitCode() calls. */
static int meo_child_observe(pid_t pid, int flags, siginfo_t *info) {
    int rc;
    do { rc = waitid(P_PID, (id_t)pid, info, WEXITED | WNOWAIT | flags); }
    while (rc < 0 && errno == EINTR);
    return rc;
}
static MeoProcessResult meo_child_collect(MeoChildProcess *child, int flags) {
    if (!child->exited) {
        siginfo_t info = {0};
        if (meo_child_observe(child->pid, flags, &info)) return meo_child_error("wait", errno);
        if (!info.si_pid) return (MeoProcessResult){0};
        child->exited = 1;
        child->status = info.si_code == CLD_EXITED ? info.si_status : 128 + info.si_status;
    }
    return (MeoProcessResult){.present = 1, .count = child->status};
}
static MeoProcessResult meo_child_stream_exit(MeoChildProcess *child) {
    return meo_child_collect(child, WNOHANG);
}
/* One reservation per live or queued child. A delayed PID owns its slot
   until waitpid consumes it. No runtime or child pointer reaches the worker. */
typedef struct MeoReapSlot {
    struct MeoReapSlot *next;
    pid_t pid;
} MeoReapSlot;
static pthread_mutex_t meo_reap_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t meo_reap_ready = PTHREAD_COND_INITIALIZER;
static MeoReapSlot *meo_reap_pending;
static size_t meo_reap_reserved;
static int meo_reap_running;

static void *meo_reap_run(void *unused) {
    (void)unused;
    pthread_mutex_lock(&meo_reap_lock);
    while (meo_reap_reserved) {
        if (!meo_reap_pending) {
            pthread_cond_wait(&meo_reap_ready, &meo_reap_lock);
            continue;
        }
        /* Detach a batch so neither the wait calls nor free hold the lock.
           A stalled PID must not prevent later children from being reaped. */
        MeoReapSlot *batch = meo_reap_pending, **tail = &batch;
        meo_reap_pending = NULL;
        pthread_mutex_unlock(&meo_reap_lock);
        size_t done = 0;
        while (*tail) {
            MeoReapSlot *slot = *tail;
            pid_t result = waitpid(slot->pid, NULL, WNOHANG);
            if (result == slot->pid || (result < 0 && errno == ECHILD)) {
                *tail = slot->next;
                free(slot);
                ++done;
            } else {
                tail = &slot->next;
            }
        }
        if (batch) {
            struct timespec retry = {0, 10000000};
            nanosleep(&retry, NULL);
        }
        pthread_mutex_lock(&meo_reap_lock);
        meo_reap_reserved -= done;
        *tail = meo_reap_pending;
        meo_reap_pending = batch;
    }
    meo_reap_running = 0;
    pthread_mutex_unlock(&meo_reap_lock);
    return NULL;
}

static int meo_reap_reserve(MeoChildProcess *child) {
    MeoReapSlot *slot = malloc(sizeof *slot);
    if (!slot) meoHostAllocationFailure();
    int error = 0;
    pthread_mutex_lock(&meo_reap_lock);
    if (!meo_reap_running) {
        pthread_attr_t attr;
        pthread_t worker;
        error = pthread_attr_init(&attr);
        if (!error) {
            error = pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
            if (!error) error = pthread_create(&worker, &attr, meo_reap_run, NULL);
            pthread_attr_destroy(&attr);
        }
        if (!error) meo_reap_running = 1;
    }
    if (!error) {
        ++meo_reap_reserved;
        child->reap = slot;
    }
    pthread_mutex_unlock(&meo_reap_lock);
    if (error) free(slot);
    return error;
}

static void meo_reap_release(MeoReapSlot *slot, pid_t pending) {
    pthread_mutex_lock(&meo_reap_lock);
    if (pending) {
        slot->pid = pending;
        slot->next = meo_reap_pending;
        meo_reap_pending = slot;
    } else {
        --meo_reap_reserved;
    }
    pthread_cond_signal(&meo_reap_ready);
    pthread_mutex_unlock(&meo_reap_lock);
    if (!pending) free(slot);
}

/* Return the still-owned PID only when the shared worker must take it. */
static pid_t meo_child_stop(pid_t pid) {
    siginfo_t info = {0};
    if (meo_child_observe(pid, WNOHANG, &info)) {
        meoHostReleaseError("MEO child cleanup: wait failed (code ", errno);
        return 0;
    }
    /* Never signal group zero or -1. An Android pre-exec failure can
       leave only the direct child before setpgid succeeds. */
    if (pid <= 1) return 0;
    struct timespec start, now, pause = {0, 1000000};
    int timed = !clock_gettime(CLOCK_MONOTONIC, &start);
    if (kill(-pid, SIGKILL) && errno != ESRCH) {
        int error = errno;
#ifdef __APPLE__
        /* Darwin can stop accepting group signals before waitid observes
           the exit. Keep the PID reserved and share the reap deadline.
           Never treat a live child's permission error as a confirmed exit. */
        if (error == EPERM) {
            for (int retry = 0; !info.si_pid; ++retry) {
                if (meo_child_observe(pid, WNOHANG, &info) || info.si_pid) break;
                if (retry == 4 || !timed || clock_gettime(CLOCK_MONOTONIC, &now) ||
                    (now.tv_sec - start.tv_sec) * 1000 + (now.tv_nsec - start.tv_nsec) / 1000000 >= MEO_CHILD_REAP_MS)
                    break;
                nanosleep(&pause, NULL);
            }
            if (info.si_pid == pid) error = 0;
        }
#endif
        if (error) meoHostReleaseError("MEO child cleanup: group termination failed (code ", error);
    }
    if (!info.si_pid && kill(pid, SIGKILL) && errno != ESRCH)
        meoHostReleaseError("MEO child cleanup: termination failed (code ", errno);
    for (;;) {
        pid_t waited = waitpid(pid, NULL, WNOHANG);
        if (waited == pid) return 0;
        if (waited < 0 && errno != EINTR) {
            meoHostReleaseError("MEO child cleanup: wait failed (code ", errno);
            return 0;
        }
        if (!timed || clock_gettime(CLOCK_MONOTONIC, &now) ||
            (now.tv_sec - start.tv_sec) * 1000 + (now.tv_nsec - start.tv_nsec) / 1000000 >= MEO_CHILD_REAP_MS)
            break;
        nanosleep(&pause, NULL);
    }
    return pid;
}
static void meo_child_release(void *object) {
    MeoChildProcess *child = (MeoChildProcess *)object;
    free(child->launch_arguments);
    free(child->launch_cwd); free(child->launch_env);
    free(child->arguments); free(child->argument_bytes);
    if (child->exit_fd_plus_one && close(child->exit_fd_plus_one - 1))
        meoHostReleaseError("MEO child cleanup: exit event close failed (code ", errno);
    if (child->reap) meo_reap_release(child->reap, child->pid > 0 ? meo_child_stop(child->pid) : 0);
    for (size_t i = 0; i < 6; ++i) {
        int error = meo_child_close(&child->fds[i]);
        if (error) meoHostReleaseError("MEO child cleanup: pipe close failed (code ", error);
    }
}
static int meo_child_pipe(MeoChildProcess *child, size_t parent, size_t other, int input) {
    int fds[2];
#ifdef __APPLE__
    if (pipe(fds)) return errno;
#else
    if (pipe2(fds, O_CLOEXEC)) return errno;
#endif
    child->fds[input ? other : parent] = fds[0]; child->fds[input ? parent : other] = fds[1];
    for (size_t i = 0; i < 2; ++i) {
        int *slot = &child->fds[i ? other : parent];
#ifdef __APPLE__
        if (fcntl(*slot, F_SETFD, FD_CLOEXEC) < 0) return errno;
#endif
        if (*slot < 3) {
            int duplicate = fcntl(*slot, F_DUPFD_CLOEXEC, 3);
            if (duplicate < 0) return errno;
            int error = meo_child_close(slot); *slot = duplicate;
            if (error) return error;
        }
    }
#ifdef __APPLE__
    if (input && fcntl(child->fds[parent], F_SETNOSIGPIPE, 1) < 0) return errno;
#endif
    int flags = fcntl(child->fds[parent], F_GETFL);
    if (flags < 0 || fcntl(child->fds[parent], F_SETFL, flags | O_NONBLOCK) < 0) return errno;
    return 0;
}
#ifdef __ANDROID__
static void meo_child_android_fail(int fd, int error) {
    const char *bytes = (const char *)&error; size_t offset = 0;
    while (offset < sizeof(error)) {
        ssize_t count = write(fd, bytes + offset, sizeof(error) - offset);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        offset += (size_t)count;
    }
    _exit(127);
}
/* Avoid allocation and locks between fork and exec; the report pipe closes on exec. */
static void meo_child_android_exec(MeoChildProcess *child, int report, const sigset_t *old,
                                  const char *path, char *candidate) {
    if (setpgid(0, 0)) meo_child_android_fail(report, errno);
    for (int signal = 1; signal < _NSIG; ++signal) {
        struct sigaction current;
        if (sigaction(signal, NULL, &current)) {
            if (errno == EINVAL) continue;
            meo_child_android_fail(report, errno);
        }
        if (current.sa_handler != SIG_DFL && current.sa_handler != SIG_IGN) {
            struct sigaction action = {0}; action.sa_handler = SIG_DFL;
            if (sigemptyset(&action.sa_mask) || sigaction(signal, &action, NULL))
                meo_child_android_fail(report, errno);
        }
    }
    if (syscall(__NR_close_range, 3u, ~0u, CLOSE_RANGE_CLOEXEC))
        meo_child_android_fail(report, errno);
    for (int i = 0; i < 3; ++i)
        if (dup2(child->fds[i + 3], i) < 0) meo_child_android_fail(report, errno);
    if (sigprocmask(SIG_SETMASK, old, NULL)) meo_child_android_fail(report, errno);
    if (!path) {
        execve(child->arguments[0], child->arguments, environ);
        meo_child_android_fail(report, errno);
    }
    int denied = 0;
    for (const char *part = path;;) {
        const char *end = strchr(part, ':');
        size_t length = end ? (size_t)(end - part) : strlen(part);
        if (length) { memcpy(candidate, part, length); candidate[length++] = '/'; }
        strcpy(candidate + length, child->arguments[0]);
        execve(candidate, child->arguments, environ);
        int error = errno;
        if (error == EACCES) denied = 1;
        else if (error != ENOENT && error != ENOTDIR) meo_child_android_fail(report, error);
        if (!end) break;
        part = end + 1;
    }
    meo_child_android_fail(report, denied ? EACCES : ENOENT);
}
static int meo_child_android_spawn(MeoChildProcess *child, const char *path, char *candidate) {
    int report[2] = {-1, -1}, error = 0;
    if (pipe2(report, O_CLOEXEC)) return errno;
    for (int i = 0; i < 2 && !error; ++i) {
        if (report[i] < 3) {
            int duplicate = fcntl(report[i], F_DUPFD_CLOEXEC, 3);
            if (duplicate < 0) error = errno;
            else { error = meo_child_close(&report[i]); report[i] = duplicate; }
        }
    }
    sigset_t all, old;
    if (!error && sigfillset(&all)) error = errno;
    if (!error) error = pthread_sigmask(SIG_BLOCK, &all, &old);
    if (!error) {
        pid_t pid = fork();
        if (!pid) meo_child_android_exec(child, report[1], &old, path, candidate);
        if (pid < 0) error = errno;
        else child->pid = pid;
        int restore_error = pthread_sigmask(SIG_SETMASK, &old, NULL);
        if (!error) error = restore_error;
        else if (restore_error) meoHostReleaseError("MEO child cleanup: signal mask restore failed (code ", restore_error);
    }
    int close_error = meo_child_close(&report[1]);
    if (!error) error = close_error;
    else if (close_error) meoHostReleaseError("MEO child cleanup: report pipe close failed (code ", close_error);
    if (!error) {
        int child_error = 0; size_t offset = 0;
        while (offset < sizeof(child_error)) {
            ssize_t count = read(report[0], (char *)&child_error + offset, sizeof(child_error) - offset);
            if (count < 0 && errno == EINTR) continue;
            if (count < 0) { error = errno; break; }
            if (!count) { if (offset) error = EIO; break; }
            offset += (size_t)count;
        }
        if (!error && offset == sizeof(child_error)) error = child_error ? child_error : EIO;
    }
    close_error = meo_child_close(&report[0]);
    if (!error) error = close_error;
    else if (close_error) meoHostReleaseError("MEO child cleanup: report pipe close failed (code ", close_error);
    return error;
}
#endif
static MeoProcessResult meo_child_stream_start(MeoChildProcess *child, MeoChildArg *values, size_t count) {
    MeoChildArg executable = values[0];
    if (child->reap) return meo_child_error("start", EINVAL);
    if (!executable.length) return meo_child_error("arguments", EINVAL);
    /* Automatic reaping would make the group identifier unsafe to retain. */
    struct sigaction disposition;
    if (sigaction(SIGCHLD, NULL, &disposition)) return meo_child_error("start", errno);
    if (disposition.sa_handler == SIG_IGN || (disposition.sa_flags & SA_NOCLDWAIT))
        return meo_child_error("start", ECHILD);
#if !defined(__ANDROID__) && !defined(__APPLE__)
    if (!posix_spawn_file_actions_addclosefrom_np) return meo_child_error("platform", ENOSYS);
#endif
    if (count > SIZE_MAX / sizeof(char *) - 1) return meo_child_error("arguments", E2BIG);
    size_t total = 0;
    for (size_t i = 0; i < count; ++i) {
        MeoChildArg text = values[i];
        if ((text.length && memchr(text.bytes, 0, text.length)) || text.length >= SIZE_MAX - total)
            return meo_child_error("arguments", EINVAL);
        total += text.length + 1;
    }
#if defined(__ANDROID__) || defined(__APPLE__)
    const char *search = NULL; size_t search_length = 0, allocation = total;
    if (!memchr(executable.bytes, '/', executable.length)) {
        search = getenv("PATH"); if (!search) search = _PATH_DEFPATH;
        search_length = strlen(search);
        if (search_length >= SIZE_MAX - total) return meo_child_error("arguments", E2BIG);
        size_t path_end = total + search_length + 1;
        if (path_end > SIZE_MAX - 2 || search_length > SIZE_MAX - path_end - 2 ||
            executable.length > SIZE_MAX - path_end - search_length - 2)
            return meo_child_error("arguments", E2BIG);
        allocation = path_end + search_length + executable.length + 2;
    }
#else
    size_t allocation = total;
#endif
    child->arguments = malloc((count + 1) * sizeof(char *));
    if (!child->arguments) meoHostAllocationFailure();
    child->argument_bytes = malloc(allocation);
    if (!child->argument_bytes) meoHostAllocationFailure();
    size_t offset = 0;
    for (size_t i = 0; i < count; ++i) {
        MeoChildArg text = values[i];
        child->arguments[i] = child->argument_bytes + offset;
        if (text.length) memcpy(child->arguments[i], text.bytes, text.length);
        offset += text.length; child->argument_bytes[offset++] = 0;
    }
    child->arguments[count] = NULL;
#if defined(__ANDROID__) || defined(__APPLE__)
    char *candidate = NULL;
    if (search) {
        memcpy(child->argument_bytes + total, search, search_length + 1);
        search = child->argument_bytes + total; candidate = child->argument_bytes + total + search_length + 1;
    }
#endif
    for (size_t i = 0; i < 3; ++i) {
        int error = meo_child_pipe(child, i, i + 3, i == 0);
        if (error) return meo_child_error("pipe", error);
    }
    int reservation = meo_reap_reserve(child);
    if (reservation) return meo_child_error("start", reservation);
#ifdef __ANDROID__
    int error = meo_child_android_spawn(child, search, candidate);
#else
    posix_spawn_file_actions_t actions;
    int error = posix_spawn_file_actions_init(&actions);
    if (error) return meo_child_error("start", error);
    for (int i = 0; i < 3 && !error; ++i)
        error = posix_spawn_file_actions_adddup2(&actions, child->fds[i + 3], i);
    short flags = POSIX_SPAWN_SETPGROUP;
#ifdef __APPLE__
    flags |= POSIX_SPAWN_CLOEXEC_DEFAULT;
    char **environment = *_NSGetEnviron();
#else
    if (!error) error = posix_spawn_file_actions_addclosefrom_np(&actions, 3);
    char **environment = environ;
#endif
    if (child->launch_env) environment = child->launch_env;
    if (!error && child->launch_cwd) {
#ifndef __APPLE__
        if (!posix_spawn_file_actions_addchdir_np) error = ENOSYS;
#endif
        if (!error) error = posix_spawn_file_actions_addchdir_np(&actions, child->launch_cwd);
    }
    posix_spawnattr_t attr;
    if (!error) error = posix_spawnattr_init(&attr);
    if (!error) {
        error = posix_spawnattr_setpgroup(&attr, 0);
        if (!error) error = posix_spawnattr_setflags(&attr, flags);
        if (!error) {
            pid_t pid;
#ifdef __APPLE__
            /* Darwin spawnp may retry ENOEXEC through a shell. Search directly
               with child-owned scratch and preserve argv[0] and file actions. */
            if (!search) {
                error = posix_spawn(&pid, child->arguments[0], &actions, &attr, child->arguments, environment);
            } else {
                int denied = 0;
                for (const char *part = search;;) {
                    const char *end = strchr(part, ':');
                    size_t length = end ? (size_t)(end - part) : strlen(part);
                    if (length) { memcpy(candidate, part, length); candidate[length++] = '/'; }
                    strcpy(candidate + length, child->arguments[0]);
                    error = posix_spawn(&pid, candidate, &actions, &attr, child->arguments, environment);
                    if (error == EACCES) denied = 1;
                    else if (error != ENOENT && error != ENOTDIR) break;
                    if (!end) { error = denied ? EACCES : ENOENT; break; }
                    part = end + 1;
                }
            }
#else
            error = posix_spawnp(&pid, child->arguments[0], &actions, &attr, child->arguments, environment);
#endif
            if (!error) child->pid = pid;
        }
        int code = posix_spawnattr_destroy(&attr);
        if (!error) error = code;
    }
    int destroy_error = posix_spawn_file_actions_destroy(&actions);
    if (!error) error = destroy_error;
    else if (destroy_error) meoHostReleaseError("MEO child cleanup: spawn actions failed (code ", destroy_error);
#endif
    if (error) return meo_child_error("start", error);
    for (size_t i = 3; i < 6; ++i) {
        error = meo_child_close(&child->fds[i]);
        if (error) return meo_child_error("close", error);
    }
    free(child->arguments); child->arguments = NULL;
    free(child->argument_bytes); child->argument_bytes = NULL;
    return (MeoProcessResult){0};
}
static MeoProcessResult meo_child_stream_read(MeoChildProcess *child, int stream, MeoChildBytes *buffer, int64_t offset, int64_t length) {
    if ((stream != 1 && stream != 2) || offset < 0 || length <= 0 ||
        (uint64_t)offset > buffer->length || (uint64_t)length > buffer->length - (size_t)offset)
        return meo_child_error("range", EINVAL);
    size_t request = (uint64_t)length > 4096 ? 4096 : (size_t)length;
    ssize_t count;
    do { count = read(child->fds[stream], buffer->bytes + (size_t)offset, request); } while (count < 0 && errno == EINTR);
    if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return (MeoProcessResult){0};
    if (count < 0) return meo_child_error("read", errno);
    MeoProcessResult result = {0}; result.count = count; result.present = count == 0; return result;
}
static MeoProcessResult meo_child_stream_write(MeoChildProcess *child, MeoChildBytes *buffer, int64_t offset, int64_t length) {
    if (offset < 0 || length <= 0 || (uint64_t)offset > buffer->length ||
        (uint64_t)length > buffer->length - (size_t)offset) return meo_child_error("range", EINVAL);
    if (child->fds[0] < 0) return meo_child_error("write", EPIPE);
#ifdef __APPLE__
    ssize_t count;
    size_t request = length > 4096 ? 4096 : (size_t)length;
    do { count = write(child->fds[0], buffer->bytes + (size_t)offset, request); } while (count < 0 && errno == EINTR);
    int error = count < 0 ? errno : 0;
#else
    sigset_t set, old, pending;
    if (sigemptyset(&set) || sigaddset(&set, SIGPIPE)) return meo_child_error("write", errno);
    if (sigprocmask(SIG_BLOCK, &set, &old)) return meo_child_error("write", errno);
    int error = 0, already_pending = 0; ssize_t count = -1;
    if (sigpending(&pending)) error = errno;
    else {
        already_pending = sigismember(&pending, SIGPIPE);
        if (already_pending < 0) error = errno;
        else {
            size_t request = (uint64_t)length > 4096 ? 4096 : (size_t)length;
            do { count = write(child->fds[0], buffer->bytes + (size_t)offset, request); } while (count < 0 && errno == EINTR);
            if (count < 0) error = errno;
            if (error == EPIPE && !already_pending) {
                struct timespec zero = {0, 0}; int signal;
                do { signal = sigtimedwait(&set, NULL, &zero); } while (signal < 0 && errno == EINTR);
                if (signal < 0 && errno != EAGAIN) error = errno;
            }
        }
    }
    if (sigprocmask(SIG_SETMASK, &old, NULL)) return meo_child_error("write", errno);
#endif
    if (error == EAGAIN || error == EWOULDBLOCK) return (MeoProcessResult){0};
    if (error) return meo_child_error("write", error);
    if (!count) return meo_child_error("write", EIO);
    MeoProcessResult result = {0}; result.count = count; return result;
}
static MeoProcessResult meo_child_stream_try_close(MeoChildProcess *child) {
    int error = meo_child_close(&child->fds[0]);
    if (error) return meo_child_error("close", error);
    MeoProcessResult result = {0}; result.count = 1; return result;
}
/* Register once while the child is ours to reap. A zombie can precede
   registration, so always recheck waitid before sleeping. */
static MeoProcessResult meo_child_exit_event(MeoChildProcess *child) {
    if (!child->exited && !child->exit_fd_plus_one) {
        int fd = -1;
#ifdef __APPLE__
        fd = kqueue();
        if (fd >= 0) {
            struct kevent change;
            EV_SET(&change, child->pid, EVFILT_PROC, EV_ADD | EV_ONESHOT, NOTE_EXIT, 0, NULL);
            if (fcntl(fd, F_SETFD, FD_CLOEXEC) || kevent(fd, &change, 1, NULL, 0, NULL) < 0) {
                int error = errno;
                close(fd);
                fd = -1;
                errno = error;
            }
        }
#elif defined(SYS_pidfd_open)
        fd = (int)syscall(SYS_pidfd_open, child->pid, 0);
#else
        errno = ENOSYS;
#endif
        if (fd < 0) {
            int error = errno;
            /* Darwin can remove an exiting process from the event registry
               before its status is visible to a nonblocking waitid. */
            if (error == ESRCH) return meo_child_collect(child, 0);
            MeoProcessResult state = meo_child_stream_exit(child);
            if (state.operation || state.present) return state;
            return meo_child_error("wait", error);
        }
        child->exit_fd_plus_one = fd + 1;
    }
    return meo_child_stream_exit(child);
}
static nfds_t meo_child_events(MeoChildProcess *child, int interests, struct pollfd *fds) {
    nfds_t count = 0;
    for (int i = 0; i < 3; ++i) {
        int bit = i == 0 ? MEO_CHILD_STDIN : i == 1 ? MEO_CHILD_STDOUT : MEO_CHILD_STDERR;
        if (interests & bit) fds[count++] = (struct pollfd){child->fds[i], i ? POLLIN : POLLOUT, 0};
    }
    if ((interests & MEO_CHILD_EXIT) && !child->exited && child->exit_fd_plus_one)
        fds[count++] = (struct pollfd){child->exit_fd_plus_one - 1, POLLIN, 0};
    return count;
}
static MeoProcessResult meo_child_stream_wait(MeoChildProcess *child, int interests, int64_t timeout) {
    if (!interests || (interests & ~15) || timeout < -1 || (timeout != -1 && (uint64_t)timeout > UINT32_MAX - 1u))
        return meo_child_error("range", EINVAL);
    struct timespec start, now;
    if (clock_gettime(CLOCK_MONOTONIC, &start)) return meo_child_error("wait", errno);
    for (;;) {
        int ready = 0; struct pollfd fds[4];
        if (interests & MEO_CHILD_EXIT) {
            MeoProcessResult state = timeout ? meo_child_exit_event(child) : meo_child_stream_exit(child);
            if (state.operation) return state;
            if (state.present) ready |= MEO_CHILD_EXIT;
        }
        if ((interests & MEO_CHILD_STDIN) && child->fds[0] < 0) return meo_child_error("write", EPIPE);
        nfds_t count = meo_child_events(child, interests, fds);
        int delay = 0;
        if (!ready && timeout != 0) {
            if (timeout < 0) delay = -1;
            else {
                if (clock_gettime(CLOCK_MONOTONIC, &now)) return meo_child_error("wait", errno);
                int64_t elapsed = (now.tv_sec - start.tv_sec) * 1000 + (now.tv_nsec - start.tv_nsec) / 1000000;
                int64_t remaining = timeout - elapsed;
                if (remaining <= 0) return (MeoProcessResult){0};
                delay = remaining > INT_MAX ? INT_MAX : (int)remaining;
            }
        }
        int status = poll(fds, count, delay);
        if (status < 0 && errno == EINTR) continue;
        if (status < 0) return meo_child_error("wait", errno);
        for (nfds_t i = 0; i < count; ++i) {
            if (fds[i].revents & POLLNVAL) return meo_child_error("wait", EBADF);
            if (fds[i].revents && fds[i].fd == child->exit_fd_plus_one - 1) {
                MeoProcessResult state = meo_child_stream_exit(child);
                if (state.operation) return state;
                if (state.present) ready |= MEO_CHILD_EXIT;
                continue;
            }
            if (fds[i].fd == child->fds[0] && (fds[i].revents & (POLLERR | POLLHUP))) return meo_child_error("write", EPIPE);
            if (fds[i].revents & (POLLIN | POLLOUT | POLLHUP | POLLERR))
                ready |= fds[i].fd == child->fds[0] ? MEO_CHILD_STDIN : fds[i].fd == child->fds[1] ? MEO_CHILD_STDOUT : MEO_CHILD_STDERR;
        }
        if (ready) { MeoProcessResult result = {0}; result.count = ready; return result; }
        if (!timeout) return (MeoProcessResult){0};
    }
}
#endif


/* -1 is EOF or no exit status. Errors carry an operation and a uint32 code. */
static int64_t meo_child_result(MeoProcessResult result) {
    if (!result.operation) return result.count;
    static const char *const names[] = {"arguments", "close", "encoding", "path", "pipe", "pipeSecurity", "platform", "random", "range", "read", "start", "stream", "wait", "write", "unsupported"};
    size_t i = 0;
    while (i < sizeof names / sizeof *names && strcmp(names[i], result.operation)) ++i;
    return -((int64_t)(i + 1) * 4294967296LL + (uint32_t)result.code);
}

/* One process-wide registration. The OS handler touches only lock-free
   static storage, never an owner, a callback or a managed allocation. */
#if defined(_WIN32) || defined(MEO_CHILD_POSIX)
static int meo_interrupt_owned;
static int meo_interrupt_flag;
_Static_assert(__atomic_always_lock_free(sizeof(int), 0), "interrupt requires atomic int");
#ifdef _WIN32
typedef struct { int reserved; } MeoSignalOwner;
static BOOL WINAPI meo_interrupt_console(DWORD event) {
    if (event != CTRL_C_EVENT && event != CTRL_BREAK_EVENT) return FALSE;
    __atomic_store_n(&meo_interrupt_flag, 1, __ATOMIC_RELAXED);
    return TRUE;
}
#else
typedef struct { struct sigaction previous_int, previous_term; } MeoSignalOwner;
static void meo_interrupt_signal(int signal_number) {
    (void)signal_number;
    __atomic_store_n(&meo_interrupt_flag, 1, __ATOMIC_RELAXED);
}
#endif
static uint8_t *meoInterruptOpen(void) {
    MeoSignalOwner *owner = calloc(1, sizeof *owner);
    if (!owner) return NULL;
    if (__atomic_exchange_n(&meo_interrupt_owned, 1, __ATOMIC_ACQ_REL)) {
        free(owner);
        return NULL;
    }
    __atomic_store_n(&meo_interrupt_flag, 0, __ATOMIC_RELAXED);
#ifdef _WIN32
    if (SetConsoleCtrlHandler(meo_interrupt_console, TRUE)) return (uint8_t *)owner;
#else
    struct sigaction action = {0};
    action.sa_handler = meo_interrupt_signal;
    action.sa_flags = SA_RESTART;
    sigemptyset(&action.sa_mask);
    if (!sigaction(SIGINT, &action, &owner->previous_int)) {
        if (!sigaction(SIGTERM, &action, &owner->previous_term)) return (uint8_t *)owner;
        if (sigaction(SIGINT, &owner->previous_int, NULL))
            meoHostReleaseError("MEO signal rollback failed (code ", errno);
    }
#endif
    __atomic_store_n(&meo_interrupt_owned, 0, __ATOMIC_RELEASE);
    free(owner);
    return NULL;
}
static int meoInterruptClose(uint8_t *handle) {
    MeoSignalOwner *owner = (MeoSignalOwner *)handle;
    int code = 0;
#ifdef _WIN32
    if (!SetConsoleCtrlHandler(meo_interrupt_console, FALSE)) code = (int)meo_process_error_code();
#else
    if (sigaction(SIGTERM, &owner->previous_term, NULL)) code = errno;
    if (sigaction(SIGINT, &owner->previous_int, NULL) && !code) code = errno;
#endif
    __atomic_store_n(&meo_interrupt_owned, 0, __ATOMIC_RELEASE);
    free(owner);
    return code;
}
static int64_t meoInterrupted(void) {
    return __atomic_load_n(&meo_interrupt_owned, __ATOMIC_ACQUIRE) &&
           __atomic_load_n(&meo_interrupt_flag, __ATOMIC_RELAXED);
}

/* A byte count includes the terminator of each NAME=value pair. Do not
   mutate the parent environment. Skip Windows drive pseudo-variables. */
static int64_t meoEnvironmentBlock(void *out, int64_t capacity) {
    int64_t used = 0;
#ifdef _WIN32
    WCHAR *block = GetEnvironmentStringsW();
    if (!block) return -1;
    for (WCHAR *p = block; *p; p += wcslen(p) + 1) {
        if (*p == L'=') continue;
        int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, p, -1, NULL, 0, NULL, NULL);
        if (!n || used > INT32_MAX - n) { used = -1; break; }
        if (used + n <= capacity && WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
                p, -1, (char *)out + used, n, NULL, NULL) != n) { used = -1; break; }
        used += n;
    }
    if (!FreeEnvironmentStringsW(block)) return -1;
#else
#ifdef __APPLE__
    char **items = *_NSGetEnviron();
#else
    extern char **environ;
    char **items = environ;
#endif
    for (; items && *items; ++items) {
        size_t n = strlen(*items) + 1;
        if (n > (size_t)(INT32_MAX - used)) return -1;
        if (used + (int64_t)n <= capacity) memcpy((char *)out + used, *items, n);
        used += (int64_t)n;
    }
#endif
    return used;
}
#else
static uint8_t *meoInterruptOpen(void) { return NULL; }
static int meoInterruptClose(uint8_t *handle) { (void)handle; return 0; }
static int64_t meoInterrupted(void) { return 0; }
static int64_t meoEnvironmentBlock(void *out, int64_t capacity) { return -1; }
#endif

/* A synchronous caller can use the operating system wait directly. */
static int64_t meoChildClock(void) {
#if defined(_WIN32)
    return (int64_t)GetTickCount64();
#elif defined(MEO_CHILD_POSIX)
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now)) return -2;
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
#else
    return -1;
#endif
}

#if defined(MEO_READINESS) && (defined(_WIN32) || defined(MEO_CHILD_POSIX)) && !defined(MEO_NO_CHILDREN)
/* Only the isolate edits this list. The shared reactor observes OS
   events and publishes a numeric ID, never a child pointer. */
typedef struct MeoChildWatch {
    struct MeoChildWatch **link, *next;
    uint64_t id;
    unsigned count, armed;
    MeoEventWatch watches[4];
#ifdef _WIN32
    HANDLE events[4];
#else
    struct pollfd events[4];
#endif
} MeoChildWatch;

static int64_t meo_watch_error(int code) {
    return meo_child_result((MeoProcessResult){"wait", code});
}
static int meo_watch_stop(MeoChildWatch *w) {
    if (w->link) {
        *w->link = w->next;
        if (w->next) w->next->link = w->link;
        w->link = NULL;
    }
    int error = 0;
    while (w->armed) {
        int status = meo_event_disarm(&w->watches[--w->armed]);
        if (!error) error = status;
    }
    return error;
}
static void meo_watch_wake_all(MeoChildProcess *child) {
    while (child->watches) {
        MeoChildWatch *w = child->watches;
        meo_watch_stop(w);
        if (w->id) meo_ready_notify(w->id);
    }
}
static uint8_t *meoWatchCreate(void) {
    MeoChildWatch *w = calloc(1, sizeof *w);
    if (!w) meoHostAllocationFailure();
    return (uint8_t *)w;
}
static void meoWatchDrop(uint8_t *bytes) {
    MeoChildWatch *w = (MeoChildWatch *)bytes;
    if (!w) return;
    meo_watch_stop(w);
    free(w);
}
static int64_t meoWatchPrepare(void *state, void *handle, int64_t mask) {
    MeoChildWatch *w = state;
    MeoChildProcess *child = handle;
    if (w->link || w->armed || mask < 1 || mask > 15) return meo_watch_error(EINVAL);
    w->id = 0;
#ifndef _WIN32
    if (mask & MEO_CHILD_EXIT) {
        MeoProcessResult exit = meo_child_exit_event(child);
        if (exit.operation) return meo_child_result(exit);
        if (exit.present) return 1;
    }
#endif
    w->count = meo_child_events(child, (int)mask, w->events);
    if (!w->count) return meo_watch_error(EINVAL);
    w->next = child->watches;
    w->link = &child->watches;
    if (w->next) w->next->link = &w->next;
    child->watches = w;
    return 0;
}
static int64_t meoWatchArm(uint8_t *bytes, uint64_t id) {
    MeoChildWatch *w = (MeoChildWatch *)bytes;
    if (!id) {
        int error = meo_watch_stop(w);
        return error ? meo_watch_error(error) : 0;
    }
    if (!w->link || w->armed) return meo_watch_error(EINVAL);
    w->id = id;
    for (; w->armed < w->count; ++w->armed) {
        unsigned i = w->armed;
#ifdef _WIN32
        int error = meo_event_arm(&w->watches[i], id, (uintptr_t)w->events[i], 0);
#else
        int error = meo_event_arm(&w->watches[i], id, w->events[i].fd, w->events[i].events);
#endif
        if (error) return meo_watch_error(error);
    }
    return 0;
}
#else
#define meo_watch_wake_all(child) ((void)0)
static uint8_t *meoWatchCreate(void) { return NULL; }
static void meoWatchDrop(uint8_t *p) { (void)p; }
static int64_t meoWatchPrepare(void *p, void *h, int64_t m) { return meo_child_result((MeoProcessResult){"unsupported", 0}); }
static int64_t meoWatchArm(uint8_t *p, uint64_t id) { return -1; }
#endif

static uint8_t *meoChildCreate(void) {
    MeoChildProcess *child = calloc(1, sizeof *child);
    if (!child) meoHostAllocationFailure();
#ifdef MEO_CHILD_POSIX
    for (size_t i = 0; i < 6; ++i) child->fds[i] = -1;
#endif
    return (uint8_t *)child;
}

static void meoChildDrop(uint8_t *handle) {
    if (!handle) return;
    meo_watch_wake_all((MeoChildProcess *)handle);
    meo_child_release(handle);
#ifndef _WIN32
    free(handle);
#endif
}

#if (defined(_WIN32) || defined(MEO_CHILD_POSIX)) && !defined(MEO_NO_CHILDREN)
/* The child owns these copies even if a later setup step unwinds. */
static int64_t meoChildOptions(void *handle, const void *data, int64_t size, int64_t count) {
#if defined(__ANDROID__)
    return meo_child_result((MeoProcessResult){"unsupported", 0});
#else
    MeoChildProcess *child = handle;
    const char *p = data;
    MeoProcessResult bad = {"arguments", EINVAL};
    if (size < 2 || size > INT32_MAX || count < -1 || count > size || child->launch_cwd)
        return meo_child_result(bad);
    const char *zero = memchr(p, 0, size);
    if (!zero || zero == p) return meo_child_result(bad);
    int64_t first = zero - p + 1, pos = first;
    for (int64_t k = 0; k < count; ++k) {
        const char *end = memchr(p + pos, 0, size - pos);
        if (!end || * (p + pos) == '=' || !memchr(p + pos, '=', end - (p + pos)))
            return meo_child_result(bad);
        pos = end - p + 1;
    }
    if (pos != size) return meo_child_result(bad);
#ifdef _WIN32
    child->launch_cwd = calloc((size_t)first, sizeof(WCHAR));
    if (!child->launch_cwd) meoHostAllocationFailure();
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, p, (int)first, child->launch_cwd, (int)first))
        return meo_child_result(bad);
    if (count >= 0) {
        int n = (int)(size-first);
        child->launch_env = calloc((size_t)n + 2, sizeof(WCHAR));
        if (!child->launch_env) meoHostAllocationFailure();
        if (n && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, p+first, n, child->launch_env, n))
            return meo_child_result(bad);
    }
#else
    child->launch_cwd = malloc((size_t)size);
    if (!child->launch_cwd) meoHostAllocationFailure();
    memcpy(child->launch_cwd, p, size);
    if (count >= 0) {
        child->launch_env = calloc((size_t)count + 1, sizeof(char *));
        if (!child->launch_env) meoHostAllocationFailure();
        for (int64_t k = 0; k < count; ++k) {
            child->launch_env[k] = child->launch_cwd + first;
            first += strlen(child->launch_env[k]) + 1;
        }
    }
#endif
    return 0;
#endif
}
static int64_t meoChildStart(void *handle, const void *data, int64_t size, int64_t count) {
    MeoChildProcess *child = handle;
    const char *bytes = data;
    if (!data || count < 1 || size < count || (uint64_t)size > SIZE_MAX ||
        (uint64_t)count > SIZE_MAX / sizeof(MeoChildArg))
        return meo_child_result((MeoProcessResult){"arguments", EINVAL});
#ifdef _WIN32
    if (count > 10922) return meo_child_result((MeoProcessResult){"arguments", ERROR_INVALID_PARAMETER});
#endif
    MeoChildArg *args = malloc((size_t)count * sizeof *args);
    if (!args) meoHostAllocationFailure();
    child->launch_arguments = args;
    size_t pos = 0, n = 0;
    while (n < (size_t)count && pos < (size_t)size) {
        const char *end = memchr(bytes + pos, 0, (size_t)size - pos);
        if (!end) break;
        size_t length = (size_t)(end - (bytes + pos));
        args[n++] = (MeoChildArg){bytes + pos, length};
        pos += length + 1;
    }
#ifdef _WIN32
    MeoProcessResult result = {"arguments", ERROR_INVALID_PARAMETER};
#else
    MeoProcessResult result = {"arguments", EINVAL};
#endif
    if (pos == (size_t)size && n == (size_t)count)
        result = meo_child_stream_start(child, args, n);
    free(args);
    child->launch_arguments = NULL;
    return meo_child_result(result);
}
static int64_t meoChildRead(void *child, int64_t stream, void *out, int64_t size, int64_t offset, int64_t length) {
    MeoChildBytes buffer = {out, (size_t)size};
    MeoProcessResult r = meo_child_stream_read(child, (int)stream, &buffer, offset, length);
    return !r.operation && r.present ? -1 : meo_child_result(r);
}
static int64_t meoChildWrite(void *child, const void *data, int64_t size, int64_t offset, int64_t length) {
    MeoChildBytes buffer = {(unsigned char *)data, (size_t)size};
    return meo_child_result(meo_child_stream_write(child, &buffer, offset, length));
}
static int64_t meoChildCloseInput(void *child) {
    meo_watch_wake_all((MeoChildProcess *)child);
    return meo_child_result(meo_child_stream_try_close(child));
}
static int64_t meoChildExit(void *child) {
    MeoProcessResult r = meo_child_stream_exit(child);
    return !r.operation && !r.present ? -1 : meo_child_result(r);
}
static int64_t meoChildWait(void *child, int64_t mask, int64_t timeout) {
    return meo_child_result(meo_child_stream_wait(child, (int)mask, timeout));
}
#else
#define MEO_CHILD_UNSUPPORTED meo_child_result((MeoProcessResult){"unsupported", 0})
static int64_t meoChildOptions(void *p, const void *d, int64_t n, int64_t c) { return MEO_CHILD_UNSUPPORTED; }
static int64_t meoChildStart(void *p, const void *d, int64_t n, int64_t c) { return MEO_CHILD_UNSUPPORTED; }
static int64_t meoChildRead(void *p, int64_t s, void *d, int64_t n, int64_t o, int64_t l) { return MEO_CHILD_UNSUPPORTED; }
static int64_t meoChildWrite(void *p, const void *d, int64_t n, int64_t o, int64_t l) { return MEO_CHILD_UNSUPPORTED; }
static int64_t meoChildCloseInput(void *p) { return MEO_CHILD_UNSUPPORTED; }
static int64_t meoChildExit(void *p) { return MEO_CHILD_UNSUPPORTED; }
static int64_t meoChildWait(void *p, int64_t m, int64_t t) { return MEO_CHILD_UNSUPPORTED; }
#endif
// meo:end
#endif
