#include <windows.h>
#include "../../test/test_process.h"
#include "../../common/package_build_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int meo_test_cancel_requested(void) {
    DWORD bytes = 0;
    return !PeekNamedPipe(GetStdHandle(STD_INPUT_HANDLE), NULL, 0, NULL, &bytes, NULL) || bytes;
}

int meo_test_run(const char *path, const char *index, int cancellable, int *cancelled) {
    wchar_t *wide = package_wide(path);
    if (!wide) {
        fputs("meo test: cannot represent test executable path\n", stderr);
        return -1;
    }
    size_t length = wcslen(wide);
    wchar_t *command = malloc((length + 4 + (index ? strlen(index) : 0)) * sizeof(*command));
    if (!command) {
        free(wide);
        fputs("meo test: cannot allocate test command line\n", stderr);
        return -1;
    }
    command[0] = L'"';
    wmemcpy(command + 1, wide, length);
    command[length + 1] = L'"';
    command[length + 2] = 0;
    if (index) {
        command[length + 2] = L' ';
        for (size_t i = 0; ; ++i) {
            command[length + 3 + i] = (wchar_t)index[i];
            if (!index[i])
                break;
        }
    }
    STARTUPINFOW startup = {0};
    PROCESS_INFORMATION child = {0};
    startup.cb = sizeof(startup);
    if (index) {
        startup.dwFlags = STARTF_USESTDHANDLES;
        startup.hStdOutput = startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
        startup.hStdInput = cancellable ? NULL : GetStdHandle(STD_INPUT_HANDLE);
    }
    HANDLE job = cancellable ? CreateJobObjectW(NULL, NULL) : NULL;
    int result = -1;
    if (cancellable) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {0};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!job || !SetInformationJobObject(job, JobObjectExtendedLimitInformation,
                                              &limits, sizeof(limits)))
            goto done;
    }
    if (!CreateProcessW(wide, command, NULL, NULL, TRUE, job ? CREATE_SUSPENDED : 0,
                        NULL, NULL, &startup, &child))
        goto done;
    if (job && (!AssignProcessToJobObject(job, child.hProcess) ||
                ResumeThread(child.hThread) == (DWORD)-1)) {
        TerminateProcess(child.hProcess, 1);
        WaitForSingleObject(child.hProcess, INFINITE);
        goto done;
    }
    DWORD wait;
    while ((wait = WaitForSingleObject(child.hProcess, job ? 25 : INFINITE)) == WAIT_TIMEOUT) {
        if (meo_test_cancel_requested()) {
            *cancelled = 1;
            TerminateJobObject(job, 1);
            wait = WaitForSingleObject(child.hProcess, INFINITE);
            break;
        }
    }
    DWORD code;
    if (wait == WAIT_OBJECT_0 && GetExitCodeProcess(child.hProcess, &code))
        result = code > INT_MAX ? 128 : (int)code;
done:
    if (result < 0)
        fprintf(stderr, "meo test: cannot run '%s' (Windows error %lu)\n", path, GetLastError());
    if (child.hThread) CloseHandle(child.hThread);
    if (child.hProcess) CloseHandle(child.hProcess);
    if (job) CloseHandle(job);
    free(command);
    free(wide);
    return result;
}
