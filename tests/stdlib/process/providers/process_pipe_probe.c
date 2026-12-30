#include <windows.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

enum { allocation_slots = 64 };
static void *live_allocations[allocation_slots];
static HANDLE handles[16];
static HMODULE libraries[4];
static int fault;
static unsigned allocation_count, fail_allocation;
static HANDLE child_endpoints[3];
static unsigned endpoint_count;
static int fail_pipe_close;
static int fail_stream_event;
static int child_started;
static LONG waits_live;
static HANDLE delayed_event, drain_gate, drain_done;
static void *deferred_child;
static PTP_WAIT WINAPI probe_wait_create(PTP_WAIT_CALLBACK callback, void *data, PTP_CALLBACK_ENVIRON env) {
    if (fault == 26) { SetLastError(ERROR_NOT_ENOUGH_MEMORY); return NULL; }
    PTP_WAIT wait = CreateThreadpoolWait(callback, data, env);
    if (wait) InterlockedIncrement(&waits_live);
    return wait;
}
static void WINAPI probe_wait_close(PTP_WAIT wait) {
    CloseThreadpoolWait(wait);
    InterlockedDecrement(&waits_live);
}
static void WINAPI probe_wait_arm(PTP_WAIT wait, HANDLE event, PFILETIME timeout) {
    if (event == delayed_event) {
        delayed_event = NULL;
        event = drain_gate;
    }
    SetThreadpoolWait(wait, event, timeout);
}
static int exit_race, exit_race_confirmed;
static HANDLE exit_race_process;
static PSECURITY_DESCRIPTOR descriptor;
static HLOCAL process_arguments;
static LPWSTR *(WINAPI *argument_parser)(LPCWSTR, int *);
static BOOL (WINAPI *security_convert)(LPCWSTR, DWORD, PSECURITY_DESCRIPTOR *, PULONG);
static BOOL (WINAPI *attribute_init)(void *, DWORD, DWORD, SIZE_T *);
static BOOL (WINAPI *attribute_update)(void *, DWORD, DWORD_PTR, void *, SIZE_T, void *, SIZE_T *);

static void *track_allocation(void *pointer) {
    if (!pointer) return NULL;
    for (size_t i = 0; i < allocation_slots; ++i)
        if (!live_allocations[i]) { live_allocations[i] = pointer; return pointer; }
    fputs("allocation tracker full\n", stderr); fflush(stderr); ExitProcess(97);
}
static void *tracked_malloc(size_t size) {
    if (++allocation_count == fail_allocation) return NULL;
    return track_allocation(malloc(size));
}
static void *tracked_calloc(size_t count, size_t size) {
    if (fault == 1 || ++allocation_count == fail_allocation) return NULL;
    return track_allocation(calloc(count, size));
}
static void tracked_free(void *pointer) {
    if (!pointer) return;
    for (size_t i = 0; i < allocation_slots; ++i)
        if (live_allocations[i] == pointer) {
            int deferred = pointer == deferred_child;
            live_allocations[i] = NULL;
            free(pointer);
            if (deferred) SetEvent(drain_done);
            return;
        }
    fputs("untracked allocation\n", stderr); fflush(stderr); ExitProcess(97);
}
static HANDLE track_handle(HANDLE handle) {
    if (!handle || handle == INVALID_HANDLE_VALUE) return handle;
    for (size_t i = 0; i < 16; ++i)
        if (!handles[i]) { handles[i] = handle; return handle; }
    fputs("handle tracker full\n", stderr);
    fflush(stderr);
    ExitProcess(97);
}
static HANDLE WINAPI tracked_job(LPSECURITY_ATTRIBUTES security, LPCWSTR name) {
    return track_handle(CreateJobObjectW(security, name));
}
static HANDLE WINAPI tracked_named_pipe(LPCWSTR name, DWORD open_mode, DWORD pipe_mode,
                                         DWORD instances, DWORD out_size, DWORD in_size,
                                         DWORD timeout, LPSECURITY_ATTRIBUTES security) {
    if (fault == 4) { SetLastError(ERROR_ACCESS_DENIED); return INVALID_HANDLE_VALUE; }
    return track_handle(CreateNamedPipeW(name, open_mode, pipe_mode, instances, out_size,
                                         in_size, timeout, security));
}
static HANDLE WINAPI tracked_file(LPCWSTR name, DWORD access, DWORD share,
                                   LPSECURITY_ATTRIBUTES security, DWORD creation,
                                   DWORD flags, HANDLE template_file) {
    if (fault == 5) { SetLastError(ERROR_ACCESS_DENIED); return INVALID_HANDLE_VALUE; }
    HANDLE handle = track_handle(CreateFileW(name, access, share, security, creation, flags, template_file));
    if (handle != INVALID_HANDLE_VALUE && endpoint_count < 3) child_endpoints[endpoint_count++] = handle;
    return handle;
}
static HANDLE WINAPI tracked_event(LPSECURITY_ATTRIBUTES security, BOOL manual, BOOL initial, LPCWSTR name) {
    if (fault == 6) { SetLastError(ERROR_ACCESS_DENIED); return NULL; }
    if (fault == 25 && child_started) { SetLastError(ERROR_ACCESS_DENIED); return NULL; }
    if (fail_stream_event && --fail_stream_event == 0) { SetLastError(ERROR_ACCESS_DENIED); return NULL; }
    return track_handle(CreateEventW(security, manual, initial, name));
}
static BOOL WINAPI tracked_connect(HANDLE pipe, LPOVERLAPPED overlapped) {
    if (fault == 7) { SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
    return ConnectNamedPipe(pipe, overlapped);
}
static BOOL WINAPI tracked_process(LPCWSTR application, LPWSTR command,
                                   LPSECURITY_ATTRIBUTES process_attributes,
                                   LPSECURITY_ATTRIBUTES thread_attributes, BOOL inherit,
                                   DWORD flags, LPVOID environment, LPCWSTR directory,
                                   LPSTARTUPINFOW startup, LPPROCESS_INFORMATION info) {
    if (fault == 18) { SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
    BOOL ok = CreateProcessW(application, command, process_attributes, thread_attributes,
                             inherit, flags, environment, directory, startup, info);
    if (ok) { track_handle(info->hProcess); track_handle(info->hThread); child_started = 1; }
    return ok;
}
static BOOL WINAPI tracked_close(HANDLE handle) {
    for (size_t i = 0; i < 16; ++i)
        if (handles[i] == handle) {
            handles[i] = NULL;
            BOOL ok = CloseHandle(handle);
            if (ok && fail_pipe_close) {
                fail_pipe_close = 0; SetLastError(ERROR_INVALID_HANDLE); return FALSE;
            }
            if (ok && fault == 19 && handle == child_endpoints[0]) {
                SetLastError(ERROR_INVALID_HANDLE); return FALSE;
            }
            return ok;
        }
    fputs("untracked pipe handle\n", stderr);
    fflush(stderr);
    ExitProcess(97);
}
static BOOL WINAPI tracked_terminate(HANDLE process, UINT code) {
    if (exit_race == 1 && process == exit_race_process) {
        if (!TerminateProcess(process, 259)) {
            fputs("stream race setup termination failed\n", stderr); ExitProcess(97);
        }
        exit_race = 2; SetLastError(ERROR_ACCESS_DENIED); return FALSE;
    }
    return TerminateProcess(process, code);
}
static DWORD WINAPI tracked_wait(HANDLE handle, DWORD timeout) {
    if (handle == delayed_event) {
        if (timeout > 250) ExitProcess(97);
        return WAIT_TIMEOUT;
    }
    if (exit_race == 2 && handle == exit_race_process) {
        if (!timeout) return WAIT_TIMEOUT;
        exit_race_confirmed = 1;
    }
    return WaitForSingleObject(handle, timeout);
}
static HMODULE WINAPI tracked_load(LPCWSTR name, HANDLE file, DWORD flags) {
    if ((fault == 2 && !wcscmp(name, L"bcrypt.dll")) ||
        (fault == 3 && !wcscmp(name, L"advapi32.dll"))) {
        SetLastError(ERROR_ACCESS_DENIED); return NULL;
    }
    HMODULE library = LoadLibraryExW(name, file, flags);
    if (library) {
        for (size_t i = 0; i < 4; ++i)
            if (!libraries[i]) { libraries[i] = library; return library; }
        fputs("library tracker full\n", stderr); fflush(stderr); ExitProcess(97);
    }
    return library;
}
static BOOL WINAPI tracked_unload(HMODULE library) {
    for (size_t i = 0; i < 4; ++i)
        if (libraries[i] == library) { libraries[i] = NULL; return FreeLibrary(library); }
    fputs("untracked library\n", stderr);
    fflush(stderr);
    ExitProcess(97);
}
static LONG WINAPI failed_random(void *algorithm, unsigned char *buffer, unsigned long length, unsigned long flags) {
    (void)algorithm; (void)buffer; (void)length; (void)flags;
    return (LONG)0xc0000001u;
}
static BOOL WINAPI tracked_security(LPCWSTR text, DWORD revision, PSECURITY_DESCRIPTOR *output, PULONG size) {
    if (fault == 11) { SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
    BOOL ok = security_convert(text, revision, output, size);
    if (ok) descriptor = *output;
    return ok;
}
static BOOL WINAPI tracked_attribute_init(void *list, DWORD count, DWORD flags, SIZE_T *size) {
    if ((fault == 16 && list) || (fault == 20 && !list)) {
        SetLastError(ERROR_ACCESS_DENIED); return FALSE;
    }
    return attribute_init(list, count, flags, size);
}
static BOOL WINAPI tracked_attribute_update(void *list, DWORD flags, DWORD_PTR attribute,
                                             void *value, SIZE_T size, void *previous, SIZE_T *returned) {
    if (fault == 17) { SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
    return attribute_update(list, flags, attribute, value, size, previous, returned);
}
static LPWSTR *WINAPI tracked_arguments(LPCWSTR command, int *count) {
    if (process_arguments) { fputs("arguments already tracked\n", stderr); fflush(stderr); ExitProcess(97); }
    LPWSTR *result = argument_parser(command, count);
    process_arguments = result;
    return result;
}
static FARPROC WINAPI tracked_address(HMODULE library, LPCSTR name) {
    if ((fault == 8 && !strcmp(name, "BCryptGenRandom")) ||
        (fault == 9 && !strcmp(name, "ConvertStringSecurityDescriptorToSecurityDescriptorW"))) {
        SetLastError(ERROR_ACCESS_DENIED); return NULL;
    }
    if ((fault == 13 && !strcmp(name, "InitializeProcThreadAttributeList")) ||
        (fault == 14 && !strcmp(name, "UpdateProcThreadAttribute")) ||
        (fault == 15 && !strcmp(name, "DeleteProcThreadAttributeList")) ||
        (fault == 23 && !strcmp(name, "CancelIoEx")) ||
        (fault == 24 && !strcmp(name, "GetTickCount64"))) {
        SetLastError(ERROR_ACCESS_DENIED); return NULL;
    }
    if (!strcmp(name, "BCryptGenRandom") && fault == 10) return (FARPROC)failed_random;
    if (!strcmp(name, "CommandLineToArgvW")) {
        argument_parser = (LPWSTR *(WINAPI *)(LPCWSTR, int *))GetProcAddress(library, name);
        return argument_parser ? (FARPROC)tracked_arguments : NULL;
    }
    if (!strcmp(name, "InitializeProcThreadAttributeList")) {
        attribute_init = (BOOL (WINAPI *)(void *, DWORD, DWORD, SIZE_T *))GetProcAddress(library, name);
        return attribute_init ? (FARPROC)tracked_attribute_init : NULL;
    }
    if (!strcmp(name, "UpdateProcThreadAttribute")) {
        attribute_update = (BOOL (WINAPI *)(void *, DWORD, DWORD_PTR, void *, SIZE_T, void *, SIZE_T *))
            GetProcAddress(library, name);
        return attribute_update ? (FARPROC)tracked_attribute_update : NULL;
    }
    if (!strcmp(name, "ConvertStringSecurityDescriptorToSecurityDescriptorW")) {
        security_convert = (BOOL (WINAPI *)(LPCWSTR, DWORD, PSECURITY_DESCRIPTOR *, PULONG))
            GetProcAddress(library, name);
        return security_convert ? (FARPROC)tracked_security : NULL;
    }
    return GetProcAddress(library, name);
}
static HLOCAL WINAPI tracked_local_free(HLOCAL memory) {
    if (memory != descriptor && memory != process_arguments) {
        fputs("untracked LocalFree allocation\n", stderr); fflush(stderr); ExitProcess(97);
    }
    HLOCAL result = LocalFree(memory);
    if (!result && memory == process_arguments) process_arguments = NULL;
    if (!result && memory == descriptor) {
        descriptor = NULL;
        if (fault == 12) { SetLastError(ERROR_INVALID_HANDLE); return memory; }
    }
    return result;
}
static void check_cleanup(void) {
    if (waits_live) { fputs("pipe wait leaked\n", stderr); ExitProcess(98); }
    for (size_t i = 0; i < allocation_slots; ++i)
        if (live_allocations[i]) { fputs("pipe allocation leaked\n", stderr); ExitProcess(98); }
    for (size_t i = 0; i < 16; ++i)
        if (handles[i]) { fputs("pipe handle leaked\n", stderr); ExitProcess(98); }
    for (size_t i = 0; i < 4; ++i)
        if (libraries[i]) { fputs("pipe library leaked\n", stderr); ExitProcess(98); }
    if (descriptor) { fputs("pipe security descriptor leaked\n", stderr); ExitProcess(98); }
    if (process_arguments) { fputs("pipe arguments leaked\n", stderr); ExitProcess(98); }
}

#define malloc tracked_malloc
#define calloc tracked_calloc
#define free tracked_free
#define CreateNamedPipeW tracked_named_pipe
#define CreateFileW tracked_file
#define CreateEventW tracked_event
#define ConnectNamedPipe tracked_connect
#define CreateJobObjectW tracked_job
#define CreateThreadpoolWait probe_wait_create
#define SetThreadpoolWait probe_wait_arm
#define CloseThreadpoolWait probe_wait_close
#define CreateProcessW tracked_process
#define CloseHandle tracked_close
#define TerminateProcess tracked_terminate
#define WaitForSingleObject tracked_wait
#define LoadLibraryExW tracked_load
#define FreeLibrary tracked_unload
#define GetProcAddress tracked_address
#define LocalFree tracked_local_free
#define main generated_main
#include "program.c"

static MeoChildArg probe_arg(const char *s) { return (MeoChildArg){s, strlen(s)}; }

static void drop_probe_child(void *handle) { meoChildDrop(handle); }
static MeoChildProcess *meo_child_new(MeoOwner *owner) {
    MeoChildProcess *child = (MeoChildProcess *)meoChildCreate();
    meo_track_value(owner, child, drop_probe_child, NULL);
    return child;
}
#undef main
#undef LocalFree
#undef GetProcAddress
#undef FreeLibrary
#undef LoadLibraryExW
#undef CloseHandle
#undef TerminateProcess
#undef WaitForSingleObject
#undef CreateThreadpoolWait
#undef SetThreadpoolWait
#undef CloseThreadpoolWait
#undef CreateProcessW
#undef CreateJobObjectW
#undef ConnectNamedPipe
#undef CreateEventW
#undef CreateFileW
#undef CreateNamedPipeW
#undef free
#undef calloc
#undef malloc

static void require(int condition, const char *message) {
    if (!condition) { fprintf(stderr, "%s\n", message); meo_cleanup_to(NULL); exit(1); }
}

static void executable_path(char *executable, int capacity) {
    WCHAR wide[MAX_PATH];
    DWORD length = GetModuleFileNameW(NULL, wide, MAX_PATH);
    require(length && length < MAX_PATH &&
            WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide, -1,
                                executable, capacity, NULL, NULL), "probe path conversion failed");
}

static void check_pipe_security(HANDLE pipe) {
    HMODULE library = LoadLibraryExW(L"advapi32.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    require(library != NULL, "security library unavailable");
    typedef DWORD (WINAPI *GetSecurity)(HANDLE, int, DWORD, PSID *, PSID *, PACL *, PACL *, PSECURITY_DESCRIPTOR *);
    typedef BOOL (WINAPI *GetAceFunction)(PACL, DWORD, LPVOID *);
    typedef BOOL (WINAPI *SidString)(PSID, LPWSTR *);
    GetSecurity get_security = (GetSecurity)GetProcAddress(library, "GetSecurityInfo");
    GetAceFunction get_ace = (GetAceFunction)GetProcAddress(library, "GetAce");
    SidString sid_string = (SidString)GetProcAddress(library, "ConvertSidToStringSidW");
    require(get_security && get_ace && sid_string, "security inspection unavailable");
    PACL acl = NULL;
    PSECURITY_DESCRIPTOR security = NULL;
    require(get_security(pipe, 6, DACL_SECURITY_INFORMATION, NULL, NULL, &acl, NULL, &security) == 0 &&
            acl && security && acl->AceCount == 2, "unexpected pipe access list");
    int owner = 0, system = 0;
    for (DWORD i = 0; i < acl->AceCount; ++i) {
        ACCESS_ALLOWED_ACE *ace = NULL;
        require(get_ace(acl, i, (LPVOID *)&ace) && ace && ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE,
                "unexpected pipe access entry");
        LPWSTR text = NULL;
        require(sid_string((PSID)&ace->SidStart, &text), "pipe SID conversion failed");
        if (!wcscmp(text, L"S-1-3-4")) owner++;
        if (!wcscmp(text, L"S-1-5-18")) system++;
        require(!LocalFree(text), "pipe SID release failed");
    }
    require(owner == 1 && system == 1, "pipe access list permits an unexpected principal");
    require(!LocalFree(security), "pipe security release failed");
    require(FreeLibrary(library), "security inspection library release failed");
}

static int stream_child(void) {
    unsigned char bytes[4096], altered[4096];
    DWORD count = 0, written = 0;
    for (;;) {
        if (!ReadFile(GetStdHandle(STD_INPUT_HANDLE), bytes, sizeof(bytes), &count, NULL)) {
            if (GetLastError() == ERROR_BROKEN_PIPE) return 0;
            return 31;
        }
        if (!count) return 0;
        for (DWORD i = 0; i < count; ++i) altered[i] = bytes[i] ^ 0xa5;
        if (!WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), bytes, count, &written, NULL) || written != count)
            return 32;
        if (!WriteFile(GetStdHandle(STD_ERROR_HANDLE), altered, count, &written, NULL) || written != count)
            return 33;
    }
}

static MeoChildProcess *start_stream_child(MeoOwner *owner, const char *mode) {
    char executable[MAX_PATH * 4];
    executable_path(executable, sizeof(executable));
    MeoChildArg arguments[] = {probe_arg(executable), probe_arg(mode)};
    MeoChildProcess *child = meo_child_new(owner);
    for (int i = 0; i < 3; ++i) {
        MeoProcessResult result = meo_child_pipe_create(&child->pipes[i], i == 0);
        require(!result.operation, "stream pipe setup failed");
    }
    MeoProcessResult result = meo_child_start(child, arguments, 2);
    require(!result.operation, "stream child start failed");
    return child;
}

static void test_stream_pressure(void) {
    enum { total = 262144 };
    MeoOwner owner;
    MeoChildProcess *child = start_stream_child(&owner, "stream-child");
    unsigned char input[7000], output[1103];
    MeoChildBytes source = {0}, destination = {0};
    source.bytes = input; source.length = sizeof(input);
    destination.bytes = output; destination.length = sizeof(output);
    MeoProcessResult invalid = meo_child_stream_write(child, &source, -1, 1);
    require(invalid.operation && invalid.code == ERROR_INVALID_PARAMETER, "invalid write range was accepted");
    invalid = meo_child_stream_read(child, 1, &destination, sizeof(output), 1);
    require(invalid.operation && invalid.code == ERROR_INVALID_PARAMETER, "invalid read range was accepted");
    invalid = meo_child_stream_wait(child, 0, 0);
    require(invalid.operation && invalid.code == ERROR_INVALID_PARAMETER, "empty wait interest was accepted");
    invalid = meo_child_stream_wait(child, MEO_CHILD_STDOUT, -2);
    require(invalid.operation && invalid.code == ERROR_INVALID_PARAMETER, "invalid wait timeout was accepted");
    size_t sent = 0, received[2] = {0, 0};
    int ended[2] = {0, 0}, closed = 0;
    uint64_t deadline = GetTickCount() + 20000u;
    while (!ended[0] || !ended[1]) {
        require(GetTickCount() < deadline, "stream pressure test timed out");
        if (sent < total) {
            size_t remaining = total - sent;
            size_t length = remaining < sizeof(input) ? remaining : sizeof(input);
            for (size_t i = 0; i < length; ++i) input[i] = (unsigned char)((sent + i) * 31u);
            MeoProcessResult result = meo_child_stream_write(child, &source, 0, (int64_t)length);
            require(!result.operation && result.count >= 0 && result.count <= 4096,
                    "stream write failed");
            sent += (size_t)result.count;
            memset(input, 0xcc, sizeof(input));
        } else if (!closed) {
            MeoProcessResult result = meo_child_stream_close_input(child);
            if (!result.operation) closed = 1;
            else require(result.code == ERROR_BUSY, "stream input close failed");
        }
        for (int stream = 1; stream <= 2; ++stream) {
            if (ended[stream - 1]) continue;
            MeoProcessResult result = meo_child_stream_read(child, stream, &destination, 0, sizeof(output));
            require(!result.operation && result.count >= 0 && result.count <= sizeof(output),
                    "stream read failed");
            for (int64_t i = 0; i < result.count; ++i) {
                unsigned char expected = (unsigned char)((received[stream - 1] + (size_t)i) * 31u);
                if (stream == 2) expected ^= 0xa5;
                require(output[i] == expected, "stream data changed or was reordered");
            }
            received[stream - 1] += (size_t)result.count;
            ended[stream - 1] = result.present;
        }
        int interests = 0;
        if (!ended[0]) interests |= MEO_CHILD_STDOUT;
        if (!ended[1]) interests |= MEO_CHILD_STDERR;
        if (!closed) interests |= MEO_CHILD_STDIN;
        if (interests) {
            MeoProcessResult result = meo_child_stream_wait(child, interests, 1000);
            require(!result.operation, "stream readiness failed");
        }
    }
    require(closed && sent == total && received[0] == total && received[1] == total,
            "stream transfer was incomplete");
    MeoProcessResult result = meo_child_stream_wait(child, MEO_CHILD_EXIT, 5000);
    require(!result.operation && (result.count & MEO_CHILD_EXIT), "child exit was not ready");
    DWORD exit_code = 0;
    require(GetExitCodeProcess(child->process, &exit_code) && !exit_code, "stream child failed");
    result = meo_child_stream_wait(child, MEO_CHILD_STDIN, 0);
    require(result.operation && result.code == ERROR_BROKEN_PIPE, "closed stdin was reported writable");
    meo_release_owner();
}

static void test_stream_pending_cleanup(int exception, int race) {
    MeoOwner owner;
    MeoExceptionFrame frame = {0};
    frame.previous = meo_exception_frames;
    frame.cleanup_boundary = meo_owners;
    frame.catch_context = meo_catch_context;
    meo_exception_frames = &frame;
    if (!setjmp(frame.target)) {
        MeoChildProcess *child = start_stream_child(&owner, "stream-hold");
        unsigned char bytes[4096] = {0};
        MeoChildBytes buffer = {0};
        buffer.bytes = bytes; buffer.length = sizeof(bytes);
        DWORD start = GetTickCount();
        MeoProcessResult result = meo_child_stream_wait(child, MEO_CHILD_STDOUT, 40);
        DWORD elapsed = GetTickCount() - start;
        require(!result.operation && !result.count && elapsed >= 20 && elapsed < 5000,
                "output-only wait did not honor its timeout");
        require(child->pipes[1].state == MEO_CHILD_PENDING && child->pipes[2].state == MEO_CHILD_PENDING,
                "output reads were not pending");
        for (int i = 0; i < 128 && child->pipes[0].state != MEO_CHILD_PENDING; ++i) {
            result = meo_child_stream_write(child, &buffer, 0, sizeof(bytes));
            require(!result.operation, "pending write setup failed");
        }
        require(child->pipes[0].state == MEO_CHILD_PENDING, "input write was not pending");
        result = meo_child_stream_close_input(child);
        require(result.operation && result.code == ERROR_BUSY, "busy stdin close was accepted");
        HANDLE observer = NULL;
        if (race) {
            require(DuplicateHandle(GetCurrentProcess(), child->process, GetCurrentProcess(), &observer,
                                    SYNCHRONIZE | PROCESS_QUERY_INFORMATION, FALSE, 0), "could not observe stream race child");
            exit_race_process = child->process;
            exit_race = 1;
        }
        if (!exception && !race) {
            drain_gate = CreateEventW(NULL, TRUE, FALSE, NULL);
            drain_done = CreateEventW(NULL, TRUE, FALSE, NULL);
            require(drain_gate && drain_done, "could not create delayed completion gates");
            deferred_child = child;
            delayed_event = child->pipes[0].io_event;
        }
        if (exception) meo_exception_jump();
        meo_release_owner();
        if (deferred_child) {
            require(!delayed_event && waits_live == 1 && WaitForSingleObject(drain_done, 0) == WAIT_TIMEOUT,
                    "pending storage released before kernel completion");
            SetEvent(drain_gate);
            require(WaitForSingleObject(drain_done, 5000) == WAIT_OBJECT_0 && !waits_live,
                    "deferred cleanup did not finish");
            deferred_child = NULL;
            CloseHandle(drain_gate);
            CloseHandle(drain_done);
        }
        if (race) {
            DWORD status = 0;
            require(exit_race_confirmed && WaitForSingleObject(observer, 5000) == WAIT_OBJECT_0 &&
                    GetExitCodeProcess(observer, &status) && status == 259, "stream race child did not finish");
            require(CloseHandle(observer), "stream race observer close failed");
            exit_race = 0;
            exit_race_process = NULL;
        }
    }
    meo_exception_frames = frame.previous;
}

static void test_stream_failure_isolation(void) {
    MeoOwner owner;
    MeoChildProcess *child = start_stream_child(&owner, "stream-no-input");
    require(WaitForSingleObject(child->process, 5000) == WAIT_OBJECT_0, "input-closing child did not exit");
    unsigned char bytes[16] = {0};
    MeoChildBytes buffer = {0};
    buffer.bytes = bytes; buffer.length = sizeof(bytes);
    MeoProcessResult result = meo_child_stream_write(child, &buffer, 0, 1);
    require(result.operation && !strcmp(result.operation, "write"), "broken stdin was not reported");
    result = meo_child_stream_wait(child, MEO_CHILD_STDOUT, 5000);
    require(!result.operation && (result.count & MEO_CHILD_STDOUT), "broken stdin blocked stdout readiness");
    result = meo_child_stream_read(child, 1, &buffer, 0, sizeof(bytes));
    require(!result.operation && result.count == 2 && !memcmp(bytes, "ok", 2),
            "broken stdin blocked stdout data");
    meo_release_owner();
}

static void test_stream_initialization_failure(int failure) {
    MeoOwner owner;
    MeoChildProcess *child = start_stream_child(&owner, "stream-hold");
    if (failure == 2) fail_stream_event = 2;
    else fault = failure;
    MeoProcessResult result = meo_child_stream_wait(child, MEO_CHILD_STDOUT, 0);
    require(result.operation && result.code == ERROR_ACCESS_DENIED, "stream setup failure was not reported");
    fault = 0;
    fail_stream_event = 0;
    result = meo_child_stream_wait(child, MEO_CHILD_STDOUT, 0);
    require(!result.operation && !result.count, "stream setup could not be retried");
    meo_release_owner();
}

int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "stream-child")) return stream_child();
    if (argc > 1 && !strcmp(argv[1], "stream-hold")) { Sleep(30000); return 0; }
    if (argc > 1 && !strcmp(argv[1], "stream-exit-259")) return 259;
    if (argc > 1 && !strcmp(argv[1], "stream-emit")) {
        const unsigned char bytes[] = {65, 0, 255};
        DWORD count = 0;
        if (!WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), bytes, sizeof(bytes), &count, NULL) ||
            count != sizeof(bytes)) return 41;
        if (!WriteFile(GetStdHandle(STD_ERROR_HANDLE), "!", 1, &count, NULL) || count != 1) return 42;
        return 7;
    }
    if (argc > 1 && !strcmp(argv[1], "stream-text")) {
        const unsigned char out_head[] = {0xe2};
        const unsigned char out_tail[] = {0x82, 0xac};
        const unsigned char err_head[] = {0xf0};
        const unsigned char err_tail[] = {0x9f, 0x99, 0x82};
        char input[64];
        DWORD count = 0, total = 0;
        if (!WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), out_head, sizeof(out_head), &count, NULL) || count != sizeof(out_head)) return 43;
        if (!WriteFile(GetStdHandle(STD_ERROR_HANDLE), err_head, sizeof(err_head), &count, NULL) || count != sizeof(err_head)) return 44;
        while (total < sizeof(input) && ReadFile(GetStdHandle(STD_INPUT_HANDLE), input + total, sizeof(input) - total, &count, NULL) && count)
            total += count;
        if (total != 16 || memcmp(input, "Hello from Meo!\n", 16)) return 45;
        if (!WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), out_tail, sizeof(out_tail), &count, NULL) || count != sizeof(out_tail)) return 46;
        if (!WriteFile(GetStdHandle(STD_ERROR_HANDLE), err_tail, sizeof(err_tail), &count, NULL) || count != sizeof(err_tail)) return 47;
        return 0;
    }
    if (argc > 1 && (!strcmp(argv[1], "stream-invalid-text") || !strcmp(argv[1], "stream-truncated-text"))) {
        unsigned char input[64], bytes[] = {0xe2, 0x82, 0xff};
        DWORD count = 0;
        while (ReadFile(GetStdHandle(STD_INPUT_HANDLE), input, sizeof(input), &count, NULL) && count) {}
        DWORD length = !strcmp(argv[1], "stream-invalid-text") ? 3 : 2;
        if (!WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), bytes, length, &count, NULL) || count != length) return 48;
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "stream-no-input")) {
        DWORD count = 0;
        CloseHandle(GetStdHandle(STD_INPUT_HANDLE));
        return !WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), "ok", 2, &count, NULL) || count != 2;
    }
    if (argc > 1 && !strcmp(argv[1], "pipe-child")) {
        char bytes[4]; DWORD count = 0;
        if (argc > 2) SetEvent((HANDLE)(uintptr_t)_strtoui64(argv[2], NULL, 10));
        if (!ReadFile(GetStdHandle(STD_INPUT_HANDLE), bytes, sizeof(bytes), &count, NULL) ||
            count != sizeof(bytes)) return 21;
        if (!WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), bytes, sizeof(bytes), &count, NULL) ||
            count != sizeof(bytes)) return 22;
        if (!WriteFile(GetStdHandle(STD_ERROR_HANDLE), "err!", 4, &count, NULL) || count != 4) return 23;
        return 0;
    }
    if (atexit(check_cleanup)) return 99;
    if (argc > 1 && !strncmp(argv[1], "run-generated-fault-", 20)) {
        fault = atoi(argv[1] + 20);
        return generated_main();
    }
    if (argc > 1 && !strncmp(argv[1], "run-generated-", 14)) {
        fail_allocation = (unsigned)strtoul(argv[1] + 14, NULL, 10);
        int status = generated_main();
        if (!strcmp(argv[1], "run-generated-count") || fail_allocation > allocation_count)
            fprintf(stderr, "allocation attempts %u\n", allocation_count);
        return status;
    }
    if (argc > 1 && !strcmp(argv[1], "stream")) {
        MeoOwner input_owner;
        MeoChildProcess *input = start_stream_child(&input_owner, "stream-hold");
        fail_pipe_close = 1;
        MeoProcessResult closed = meo_child_stream_close_input(input);
        require(closed.operation && closed.code == ERROR_INVALID_HANDLE && !input->pipes[0].parent,
                "failed close retained the child input handle");
        require(!meo_child_stream_close_input(input).operation, "child input close was retried");
        meo_release_owner();
        test_stream_pressure();
        test_stream_pending_cleanup(0, 0);
        test_stream_pending_cleanup(1, 0);
        test_stream_pending_cleanup(0, 1);
        test_stream_failure_isolation();
        test_stream_initialization_failure(23);
        test_stream_initialization_failure(24);
        test_stream_initialization_failure(2);
        puts("PASS child streaming and cleanup");
        return 0;
    }
    if (argc > 1 && !strncmp(argv[1], "alloc-", 6))
        fail_allocation = (unsigned)strtoul(argv[1] + 6, NULL, 10);
    else if (argc > 1) fault = atoi(argv[1]);
    MeoOwner owner;
    MeoChildProcess *child = meo_child_new(&owner);
    if (fault >= 13) {
        for (int i = 0; i < (fault == 22 ? 2 : 3); ++i) {
            MeoProcessResult pipe_result = meo_child_pipe_create(&child->pipes[i], i == 0 && fault != 21);
            require(!pipe_result.operation, "launch-failure pipe setup failed");
        }
        char path[MAX_PATH * 4];
        executable_path(path, sizeof(path));
        MeoChildArg args[] = {probe_arg(path), probe_arg("pipe-child")};
        MeoProcessResult launch = meo_child_start(child, args, 2);
        require(launch.operation && launch.code &&
                ((fault <= 15 && !strcmp(launch.operation, "platform")) ||
                 (((fault >= 16 && fault <= 18) || fault == 20) && !strcmp(launch.operation, "start")) ||
                 (fault == 19 && !strcmp(launch.operation, "close")) ||
                 (fault == 26 && !child_started && !strcmp(launch.operation, "start")) ||
                 (fault >= 21 && fault <= 22 && !strcmp(launch.operation, "pipe"))),
                "redirected launch failure was not reported");
        meo_release_owner();
        puts("PASS redirected child failure cleanup");
        return 0;
    }
    MeoProcessResult result = meo_child_pipe_create(&child->pipes[0], 0);
    if (fault) {
        DWORD expected = fault == 10 ? 0xc0000001u : fault == 12 ? ERROR_INVALID_HANDLE : ERROR_ACCESS_DENIED;
        require(result.operation && result.code == expected, "pipe failure was not reported");
        meo_release_owner();
        puts("PASS pipe failure cleanup");
        return 0;
    }
    require(!result.operation && child->pipes[0].parent && child->pipes[0].child &&
            !child->pipes[0].connect_event, "output pipe creation failed");
    result = meo_child_pipe_create(&child->pipes[1], 1);
    require(!result.operation && child->pipes[1].parent && child->pipes[1].child,
            "input pipe creation failed");
    result = meo_child_pipe_create(&child->pipes[2], 0);
    require(!result.operation && child->pipes[2].parent && child->pipes[2].child,
            "error pipe creation failed");
    result = meo_child_pipe_create(&child->pipes[2], 0);
    require(result.operation && result.code == ERROR_INVALID_PARAMETER, "duplicate pipe creation was accepted");
    DWORD flags = 0;
    require(GetHandleInformation(child->pipes[0].parent, &flags) && !(flags & HANDLE_FLAG_INHERIT),
            "parent pipe handle is inheritable");
    require(GetHandleInformation(child->pipes[0].child, &flags) && (flags & HANDLE_FLAG_INHERIT),
            "child pipe handle is not inheritable");
    check_pipe_security(child->pipes[0].parent);

    char source[] = {0, (char)0xff, 'A', (char)0x80}, received[4] = {0};
    DWORD transferred = 0;
    require(WriteFile(child->pipes[0].child, source, sizeof(source), &transferred, NULL) &&
            transferred == sizeof(source), "child pipe write failed");
    OVERLAPPED operation = {0};
    operation.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    require(operation.hEvent != NULL, "read event creation failed");
    BOOL immediate = ReadFile(child->pipes[0].parent, received, sizeof(received), &transferred, &operation);
    if (!immediate) {
        require(GetLastError() == ERROR_IO_PENDING &&
                WaitForSingleObject(operation.hEvent, 5000) == WAIT_OBJECT_0 &&
                GetOverlappedResult(child->pipes[0].parent, &operation, &transferred, FALSE),
                "overlapped pipe read failed");
    }
    require(transferred == sizeof(source) && !memcmp(source, received, sizeof(source)),
            "output pipe bytes changed");
    require(CloseHandle(operation.hEvent), "read event close failed");

    memset(&operation, 0, sizeof(operation));
    operation.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    require(operation.hEvent != NULL, "write event creation failed");
    immediate = WriteFile(child->pipes[1].parent, source, sizeof(source), &transferred, &operation);
    if (!immediate) {
        require(GetLastError() == ERROR_IO_PENDING &&
                WaitForSingleObject(operation.hEvent, 5000) == WAIT_OBJECT_0 &&
                GetOverlappedResult(child->pipes[1].parent, &operation, &transferred, FALSE),
                "overlapped pipe write failed");
    }
    require(transferred == sizeof(source), "input pipe write was incomplete");
    require(ReadFile(child->pipes[1].child, received, sizeof(received), &transferred, NULL) &&
            transferred == sizeof(source) && !memcmp(source, received, sizeof(source)),
            "input pipe bytes changed");
    require(CloseHandle(operation.hEvent), "write event close failed");
    fail_pipe_close = argc > 1 && !strcmp(argv[1], "pipe-close-failure");
    meo_release_owner();

    char executable[MAX_PATH * 4];
    executable_path(executable, sizeof(executable));
    SECURITY_ATTRIBUTES inherit_security = {sizeof(inherit_security), NULL, TRUE};
    HANDLE sentinel = CreateEventW(&inherit_security, TRUE, FALSE, NULL);
    require(sentinel != NULL, "sentinel event creation failed");
    char sentinel_value[32];
    sprintf(sentinel_value, "%llu", (unsigned long long)(uintptr_t)sentinel);
    MeoChildArg arguments[] = {probe_arg(executable), probe_arg("pipe-child"),
                            probe_arg(sentinel_value)};
    child = meo_child_new(&owner);
    for (int i = 0; i < 3; ++i) {
        result = meo_child_pipe_create(&child->pipes[i], i == 0);
        require(!result.operation, "child pipe setup failed");
    }
    result = meo_child_start(child, arguments, 3);
    require(!result.operation && child->process, "redirected child start failed");
    for (int i = 0; i < 3; ++i)
        require(!child->pipes[i].child, "parent retained an inherited pipe handle");
    memset(&operation, 0, sizeof(operation));
    operation.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    require(operation.hEvent != NULL, "child write event creation failed");
    immediate = WriteFile(child->pipes[0].parent, source, sizeof(source), &transferred, &operation);
    if (!immediate) {
        require(GetLastError() == ERROR_IO_PENDING &&
                WaitForSingleObject(operation.hEvent, 5000) == WAIT_OBJECT_0 &&
                GetOverlappedResult(child->pipes[0].parent, &operation, &transferred, FALSE),
                "child input write failed");
    }
    require(transferred == sizeof(source), "child input write was incomplete");
    require(CloseHandle(operation.hEvent), "child write event close failed");
    require(WaitForSingleObject(child->process, 5000) == WAIT_OBJECT_0, "redirected child did not exit");
    DWORD exit_code = 0;
    require(GetExitCodeProcess(child->process, &exit_code) && exit_code == 0, "redirected child failed");
    require(WaitForSingleObject(sentinel, 0) == WAIT_TIMEOUT, "unrelated handle was inherited");
    require(CloseHandle(sentinel), "sentinel event close failed");
    for (int i = 1; i < 3; ++i) {
        memset(&operation, 0, sizeof(operation));
        operation.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
        require(operation.hEvent != NULL, "child read event creation failed");
        immediate = ReadFile(child->pipes[i].parent, received, sizeof(received), &transferred, &operation);
        if (!immediate) {
            require(GetLastError() == ERROR_IO_PENDING &&
                    WaitForSingleObject(operation.hEvent, 5000) == WAIT_OBJECT_0 &&
                    GetOverlappedResult(child->pipes[i].parent, &operation, &transferred, FALSE),
                    "child output read failed");
        }
        require(transferred == sizeof(received) &&
                !memcmp(received, i == 1 ? source : "err!", sizeof(received)), "child output bytes changed");
        require(CloseHandle(operation.hEvent), "child read event close failed");
        memset(&operation, 0, sizeof(operation));
        operation.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
        require(operation.hEvent != NULL, "EOF event creation failed");
        immediate = ReadFile(child->pipes[i].parent, received, sizeof(received), &transferred, &operation);
        if (immediate) require(transferred == 0, "unexpected bytes after child exit");
        else {
            DWORD error = GetLastError();
            if (error == ERROR_IO_PENDING) {
                require(WaitForSingleObject(operation.hEvent, 5000) == WAIT_OBJECT_0, "EOF did not arrive");
                immediate = GetOverlappedResult(child->pipes[i].parent, &operation, &transferred, FALSE);
                error = immediate ? 0 : GetLastError();
            }
            require((immediate && transferred == 0) || error == ERROR_BROKEN_PIPE,
                    "pipe EOF was not reported");
        }
        require(CloseHandle(operation.hEvent), "EOF event close failed");
    }
    meo_release_owner();

    MeoExceptionFrame frame = {0};
    frame.previous = meo_exception_frames;
    frame.cleanup_boundary = meo_owners;
    frame.catch_context = meo_catch_context;
    meo_exception_frames = &frame;
    volatile HANDLE exception_observer = NULL;
    if (!setjmp(frame.target)) {
        child = meo_child_new(&owner);
        for (int i = 0; i < 3; ++i) {
            result = meo_child_pipe_create(&child->pipes[i], i == 0);
            require(!result.operation, "exception-test pipe setup failed");
        }
        result = meo_child_start(child, arguments, 2);
        require(!result.operation && child->process, "exception-test child start failed");
        HANDLE duplicate = NULL;
        require(DuplicateHandle(GetCurrentProcess(), child->process, GetCurrentProcess(), &duplicate,
                                SYNCHRONIZE, FALSE, 0), "exception-test observer creation failed");
        exception_observer = duplicate;
        meo_exception_jump();
    }
    meo_exception_frames = frame.previous;
    /* Allocation injection can interrupt setup before the synthetic jump.
       Propagate the real failure after unwinding, before inspecting the child. */
    if (meo_pending_exception || meo_control_unwinding()) meo_exception_forward();
    require(exception_observer &&
            WaitForSingleObject((HANDLE)exception_observer, 5000) == WAIT_OBJECT_0,
            "exception cleanup did not stop child");
    require(CloseHandle((HANDLE)exception_observer), "exception-test observer close failed");
    puts("PASS owned overlapped pipe pairs");
    return 0;
}
