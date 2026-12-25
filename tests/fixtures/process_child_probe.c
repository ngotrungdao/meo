#include <windows.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

static void *live[64];
static unsigned attempts, fail_at;
static HANDLE child_process, child_thread, child_job;
static HANDLE WINAPI tracked_job(LPSECURITY_ATTRIBUTES security, LPCWSTR name) {
    if (child_job) ExitProcess(97);
    return child_job = CreateJobObjectW(security, name);
}
static int fail_start, fail_terminate, fail_close, delay_exit;
static int fail_lookup;
static int exit_race, exit_race_confirmed, fail_confirmation;

static void *track(void *pointer) {
    if (!pointer) return NULL;
    for (size_t i = 0; i < 64; ++i)
        if (!live[i]) { live[i] = pointer; return pointer; }
    fputs("allocation tracking overflow\n", stderr);
    ExitProcess(97);
}
static void *tracked_malloc(size_t size) {
    if (++attempts == fail_at) return NULL;
    return track(malloc(size));
}
static void *tracked_calloc(size_t count, size_t size) {
    if (++attempts == fail_at) return NULL;
    return track(calloc(count, size));
}
static void tracked_free(void *pointer) {
    if (!pointer) return;
    for (size_t i = 0; i < 64; ++i)
        if (live[i] == pointer) { live[i] = NULL; free(pointer); return; }
    fputs("untracked or double free\n", stderr);
    ExitProcess(97);
}
static BOOL WINAPI tracked_create(LPCWSTR application, LPWSTR command,
                                   LPSECURITY_ATTRIBUTES process_attributes,
                                   LPSECURITY_ATTRIBUTES thread_attributes, BOOL inherit,
                                   DWORD flags, LPVOID environment, LPCWSTR directory,
                                   LPSTARTUPINFOW startup, LPPROCESS_INFORMATION info) {
    if (fail_start) { SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
    if (child_process || child_thread) { fputs("child handle already live\n", stderr); ExitProcess(97); }
    BOOL ok = CreateProcessW(application, command, process_attributes, thread_attributes,
                             inherit, flags, environment, directory, startup, info);
    if (ok) { child_process = info->hProcess; child_thread = info->hThread; }
    return ok;
}
static BOOL WINAPI tracked_close(HANDLE handle) {
    int is_thread = handle == child_thread;
    if (handle == child_job) child_job = NULL;
    else if (handle == child_process) child_process = NULL;
    else if (handle == child_thread) child_thread = NULL;
    else { fputs("untracked child handle\n", stderr); ExitProcess(97); }
    BOOL ok = CloseHandle(handle);
    if (ok && fail_close && is_thread) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    return ok;
}
static BOOL WINAPI tracked_terminate(HANDLE process, UINT code) {
    if (fail_terminate) { SetLastError(fail_terminate == 1 ? ERROR_ACCESS_DENIED : ERROR_INVALID_HANDLE); return FALSE; }
    if (exit_race == 1) {
        if (!TerminateProcess(process, 259)) { fputs("race setup termination failed\n", stderr); ExitProcess(97); }
        exit_race = 2;
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    return TerminateProcess(process, code);
}
static DWORD WINAPI tracked_wait(HANDLE handle, DWORD timeout) {
    if (delay_exit && handle == child_process && timeout) {
        if (timeout > 250) ExitProcess(97);
        delay_exit = 0;
        return WAIT_TIMEOUT;
    }
    if (exit_race == 2 && handle == child_process) {
        if (!timeout) return WAIT_TIMEOUT;
        exit_race_confirmed = 1;
        if (fail_confirmation) { SetLastError(ERROR_INVALID_HANDLE); return WAIT_FAILED; }
    }
    return WaitForSingleObject(handle, timeout);
}
static DWORD WINAPI tracked_environment(LPCWSTR name, LPWSTR buffer, DWORD size) {
    if ((fail_lookup == 1 && !buffer) || (fail_lookup == 2 && buffer)) {
        SetLastError(ERROR_ACCESS_DENIED); return 0;
    }
    return GetEnvironmentVariableW(name, buffer, size);
}
static DWORD WINAPI tracked_search(LPCWSTR path, LPCWSTR name, LPCWSTR extension,
                                    DWORD size, LPWSTR buffer, LPWSTR *part) {
    if ((fail_lookup == 3 && !buffer) || (fail_lookup == 5 && buffer)) {
        SetLastError(ERROR_ACCESS_DENIED); return 0;
    }
    if (fail_lookup == 4 && buffer) return size + 1;
    return SearchPathW(path, name, extension, size, buffer, part);
}
static void check_cleanup(void) {
    for (size_t i = 0; i < 64; ++i)
        if (live[i]) { fputs("child allocation leaked\n", stderr); ExitProcess(98); }
    if (child_process || child_thread || child_job) { fputs("child handle leaked\n", stderr); ExitProcess(98); }
}

#define malloc tracked_malloc
#define calloc tracked_calloc
#define free tracked_free
#define CreateJobObjectW tracked_job
#define CreateProcessW tracked_create
#define CloseHandle tracked_close
#define TerminateProcess tracked_terminate
#define WaitForSingleObject tracked_wait
#define GetEnvironmentVariableW tracked_environment
#define SearchPathW tracked_search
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
#undef SearchPathW
#undef GetEnvironmentVariableW
#undef TerminateProcess
#undef WaitForSingleObject
#undef CloseHandle
#undef CreateProcessW
#undef CreateJobObjectW
#undef free
#undef calloc
#undef malloc

static void require(int condition, const char *message) {
    if (!condition) { fprintf(stderr, "%s\n", message); exit(1); }
}

int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "child")) {
        if (argc > 2 && !strcmp(argv[2], "hold")) { Sleep(4000); return 0; }
        if (argc > 3 && !strcmp(argv[2], "race")) {
            HANDLE event = OpenEventA(EVENT_MODIFY_STATE, FALSE, argv[3]);
            if (!event || !SetEvent(event) || !CloseHandle(event)) return 19;
            ExitProcess(259);
        }
        return argc == 6 && !strcmp(argv[3], "two words") &&
               !strcmp(argv[4], "quote\"here") && !strcmp(argv[5], "tail\\") ? 17 : 18;
    }
    if (atexit(check_cleanup)) return 99;
    if (argc > 1) fail_at = (unsigned)strtoul(argv[1], NULL, 10);
    WCHAR wide[MAX_PATH];
    DWORD length = GetModuleFileNameW(NULL, wide, MAX_PATH);
    require(length && length < MAX_PATH, "could not get probe path");
    char executable[MAX_PATH * 4];
    require(WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide, -1,
                                executable, sizeof(executable), NULL, NULL) > 0,
            "could not encode probe path");
    MeoChildArg arguments[] = {
        probe_arg(executable), probe_arg("child"), probe_arg("exit"),
        probe_arg("two words"), probe_arg("quote\"here"), probe_arg("tail\\")
    };
    MeoOwner owner;
    MeoChildProcess *child = meo_child_new(&owner);
    if (argc > 1 && (!strcmp(argv[1], "exit-race") || !strcmp(argv[1], "exit-race-wait-failure"))) {
        arguments[2] = probe_arg("hold");
        MeoProcessResult race_result = meo_child_start(child, arguments, 3);
        require(!race_result.operation && child->process, "could not start race-test child");
        HANDLE observer = NULL;
        require(DuplicateHandle(GetCurrentProcess(), child->process, GetCurrentProcess(), &observer,
                                SYNCHRONIZE | PROCESS_QUERY_INFORMATION, FALSE, 0), "could not observe race-test child");
        exit_race = 1;
        fail_confirmation = !strcmp(argv[1], "exit-race-wait-failure");
        meo_cleanup_to(NULL);
        require(exit_race_confirmed, "race exit was not confirmed with a bounded wait");
        DWORD status = 0;
        require(WaitForSingleObject(observer, 5000) == WAIT_OBJECT_0 &&
                GetExitCodeProcess(observer, &status) && status == 259,
                "race-test child did not finish with exit status 259");
        require(CloseHandle(observer), "race-test observer close failed");
        puts("PASS child exit race cleanup");
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "exit-race-stress")) {
        char event_name[64];
        snprintf(event_name, sizeof(event_name), "meo-exit-race-%lu", (unsigned long)GetCurrentProcessId());
        HANDLE event = CreateEventA(NULL, TRUE, FALSE, event_name);
        require(event != NULL, "could not create race event");
        arguments[2] = probe_arg("race");
        arguments[3] = probe_arg(event_name);
        for (int i = 0; i < 64; ++i) {
            require(ResetEvent(event), "could not reset race event");
            MeoProcessResult race_result = meo_child_start(child, arguments, 4);
            require(!race_result.operation && child->process, "could not start stress-test child");
            HANDLE observer = NULL;
            require(DuplicateHandle(GetCurrentProcess(), child->process, GetCurrentProcess(), &observer,
                                    SYNCHRONIZE | PROCESS_QUERY_INFORMATION, FALSE, 0), "could not observe stress-test child");
            require(WaitForSingleObject(event, 5000) == WAIT_OBJECT_0, "stress-test child did not signal");
            meo_release_owner();
            DWORD status = 0;
            require(WaitForSingleObject(observer, 5000) == WAIT_OBJECT_0 &&
                    GetExitCodeProcess(observer, &status) && (status == 1 || status == 259),
                    "stress-test child did not finish");
            require(CloseHandle(observer), "stress-test observer close failed");
            if (i != 63) child = meo_child_new(&owner);
        }
        require(CloseHandle(event), "race event close failed");
        puts("PASS child exit race stress");
        return 0;
    }
    if (argc > 1 && !strncmp(argv[1], "lookup-fault-", 13)) {
        fail_lookup = atoi(argv[1] + 13);
        WCHAR *separator = wcsrchr(wide, L'\\');
        char *name = strrchr(executable, '\\');
        require(separator && name, "lookup failure setup failed");
        *separator = 0;
        require(SetEnvironmentVariableW(L"PATH", wide), "could not set failure-test PATH");
        arguments[0] = probe_arg(name + 1);
        MeoProcessResult failure_result = meo_child_start(child, arguments, 6);
        require(failure_result.operation && !strcmp(failure_result.operation, "path") &&
                failure_result.code == (fail_lookup == 4 ? ERROR_INSUFFICIENT_BUFFER : ERROR_ACCESS_DENIED),
                "lookup failure was not reported");
        meo_release_owner();
        puts("PASS child lookup failure cleanup");
        return 0;
    }
    if (argc > 1 && (!strcmp(argv[1], "terminate-failure") || !strcmp(argv[1], "terminate-other-failure") || !strcmp(argv[1], "close-failure") || !strcmp(argv[1], "slow-exit"))) {
        arguments[2] = probe_arg("hold");
        MeoProcessResult failure_result = meo_child_start(child, arguments, 3);
        require(!failure_result.operation && child->process, "could not start failure-test child");
        HANDLE observer = NULL;
        require(DuplicateHandle(GetCurrentProcess(), child->process, GetCurrentProcess(), &observer,
                                SYNCHRONIZE, FALSE, 0), "could not observe failure-test child");
        require(WaitForSingleObject(observer, 0) == WAIT_TIMEOUT, "failure-test child exited too soon");
        fail_terminate = !strcmp(argv[1], "terminate-failure") ? 1 :
                         !strcmp(argv[1], "terminate-other-failure") ? 2 : 0;
        fail_close = !strcmp(argv[1], "close-failure");
        delay_exit = !strcmp(argv[1], "slow-exit");
        DWORD cleanup_start = GetTickCount();
        meo_cleanup_to(NULL);
        require(!delay_exit && GetTickCount() - cleanup_start < 2000, "termination blocked cleanup");
        /* Closing the job can complete termination even if the direct request failed. */
        require(WaitForSingleObject(observer, 5000) == WAIT_OBJECT_0, "failure-test child did not exit");
        require(CloseHandle(observer), "failure-test observer close failed");
        puts("PASS owned child cleanup failure reporting");
        return 0;
    }
    MeoProcessResult result = meo_child_start(child, arguments, 6);
    require(!result.operation && child->process && child->thread, "could not start child");
    MeoProcessResult repeated = meo_child_start(child, arguments, 6);
    require(repeated.operation && !strcmp(repeated.operation, "start") &&
            repeated.code == ERROR_INVALID_PARAMETER, "second child start was not rejected");
    DWORD wait = WaitForSingleObject(child->process, 5000);
    if (wait != WAIT_OBJECT_0) {
        meo_release_owner();
        require(0, "child did not finish");
    }
    DWORD code = 0;
    require(GetExitCodeProcess(child->process, &code) && code == 17, "child arguments or status incorrect");
    meo_release_owner();
    require(!child_process && !child_thread, "completed child handles leaked");

    child = meo_child_new(&owner);
    arguments[2] = probe_arg("hold");
    result = meo_child_start(child, arguments, 3);
    require(!result.operation && child->process, "could not start long-running child");
    HANDLE observer = NULL;
    require(DuplicateHandle(GetCurrentProcess(), child->process, GetCurrentProcess(), &observer,
                            SYNCHRONIZE, FALSE, 0), "could not observe child");
    require(WaitForSingleObject(observer, 0) == WAIT_TIMEOUT, "child exited too soon");
    meo_cleanup_to(NULL);
    require(WaitForSingleObject(observer, 5000) == WAIT_OBJECT_0, "scope cleanup did not stop child");
    require(CloseHandle(observer), "observer close failed");
    require(!child_process && !child_thread, "running child handles leaked");

    child = meo_child_new(&owner);
    fail_start = 1;
    result = meo_child_start(child, arguments, 3);
    require(result.operation && !strcmp(result.operation, "start") &&
            result.code == ERROR_ACCESS_DENIED && !child_process && !child_thread,
            "start failure not reported");
    fail_start = 0;
    meo_release_owner();

    char missing[MAX_PATH * 4 + 16];
    require(strlen(executable) + sizeof(".missing") <= sizeof(missing), "probe path too long");
    strcpy(missing, executable);
    strcat(missing, ".missing");
    child = meo_child_new(&owner);
    arguments[0] = probe_arg(missing);
    result = meo_child_start(child, arguments, 3);
    require(result.operation && !strcmp(result.operation, "start") &&
            result.code != 0 && !child_process && !child_thread, "missing executable not reported");
    meo_release_owner();

    child = meo_child_new(&owner);
    arguments[0] = probe_arg(".\\relative.exe");
    result = meo_child_start(child, arguments, 3);
    require(result.operation && !strcmp(result.operation, "path") &&
            result.code == ERROR_INVALID_NAME, "relative executable accepted");
    meo_release_owner();

    WCHAR non_directory[MAX_PATH];
    wcscpy(non_directory, wide);
    WCHAR *separator = wcsrchr(wide, L'\\');
    require(separator != NULL, "probe executable directory unavailable");
    *separator = 0;
    WCHAR search_path[MAX_PATH * 2 + 2];
    require(wcslen(non_directory) + wcslen(wide) + 2 <= sizeof(search_path) / sizeof(search_path[0]),
            "test PATH is too long");
    wcscpy(search_path, non_directory);
    wcscat(search_path, L";");
    wcscat(search_path, wide);
    require(SetEnvironmentVariableW(L"PATH", search_path), "could not set test PATH");
    char *name = strrchr(executable, '\\');
    require(name && strlen(name + 1) > 4, "probe executable name unavailable");
    char bare_name[MAX_PATH * 4];
    strcpy(bare_name, name + 1);
    require(!strcmp(bare_name + strlen(bare_name) - 4, ".exe"), "unexpected probe extension");
    bare_name[strlen(bare_name) - 4] = 0;
    arguments[0] = probe_arg(bare_name);
    arguments[2] = probe_arg("exit");
    child = meo_child_new(&owner);
    result = meo_child_start(child, arguments, 6);
    require(!result.operation && child->process, "PATH executable lookup failed");
    require(WaitForSingleObject(child->process, 5000) == WAIT_OBJECT_0 &&
            GetExitCodeProcess(child->process, &code) && code == 17, "PATH child arguments or status incorrect");
    meo_release_owner();

    arguments[0] = probe_arg(name + 1);
    child = meo_child_new(&owner);
    result = meo_child_start(child, arguments, 6);
    require(!result.operation && child->process, "PATH lookup with extension failed");
    require(WaitForSingleObject(child->process, 5000) == WAIT_OBJECT_0 &&
            GetExitCodeProcess(child->process, &code) && code == 17, "explicit extension child failed");
    meo_release_owner();

    require(SetCurrentDirectoryW(wide), "could not set test working directory");
    require(SetEnvironmentVariableW(L"PATH", non_directory),
            "could not isolate test PATH");
    child = meo_child_new(&owner);
    result = meo_child_start(child, arguments, 6);
    require(result.operation && !strcmp(result.operation, "path") && result.code != 0,
            "lookup searched outside PATH");
    meo_release_owner();

    require(SetEnvironmentVariableW(L"PATH", NULL), "could not clear test PATH");
    child = meo_child_new(&owner);
    result = meo_child_start(child, arguments, 6);
    require(result.operation && !strcmp(result.operation, "path") && result.code == ERROR_FILE_NOT_FOUND,
            "missing PATH was not reported");
    meo_release_owner();
    puts("PASS owned child startup and cleanup");
    return 0;
}
