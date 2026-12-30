#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef HANDLE PseudoConsole;
typedef HRESULT (WINAPI *CreatePseudoConsoleFn)(COORD, HANDLE, HANDLE, DWORD, PseudoConsole *);
typedef void (WINAPI *ClosePseudoConsoleFn)(PseudoConsole);
typedef BOOL (WINAPI *InitAttributesFn)(void *, DWORD, DWORD, SIZE_T *);
typedef BOOL (WINAPI *UpdateAttributeFn)(void *, DWORD, SIZE_T, void *, SIZE_T, void *, SIZE_T *);
typedef void (WINAPI *DeleteAttributesFn)(void *);

typedef struct {
    STARTUPINFOA startup;
    void *attributes;
} ExtendedStartupInfo;

static int contains_visible(const char *output, size_t length, const char *expected) {
    char visible[16384];
    size_t i = 0, used = 0;
    while (i < length) {
        unsigned char c = (unsigned char)output[i++];
        if (c == 0x1b && i < length) {
            unsigned char kind = (unsigned char)output[i++];
            if (kind == '[') {
                while (i < length) {
                    c = (unsigned char)output[i++];
                    if (c >= 0x40 && c <= 0x7e) break;
                }
            } else if (kind == ']') {
                while (i < length) {
                    c = (unsigned char)output[i++];
                    if (c == 7) break;
                    if (c == 0x1b && i < length && output[i] == '\\') { ++i; break; }
                }
            }
        } else if (c >= 0x20 || c == '\n' || c == '\r') {
            visible[used++] = (char)c;
        }
    }
    visible[used] = 0;
    return strstr(visible, expected) != NULL;
}

static int wait_for(HANDLE pipe, HANDLE process, char *output, size_t *used, const char *expected) {
    DWORD started = GetTickCount();
    DWORD exited_at = 0;
    if (contains_visible(output, *used, expected)) return 1;
    while (GetTickCount() - started < 10000) {
        DWORD available = 0, count = 0;
        if (!PeekNamedPipe(pipe, NULL, 0, NULL, &available, NULL))
            return 0;
        if (available) {
            size_t remaining = 16383 - *used;
            if (!remaining) return 0;
            if (available > remaining) available = (DWORD)remaining;
            if (!ReadFile(pipe, output + *used, available, &count, NULL)) return 0;
            *used += count;
            output[*used] = 0;
            if (contains_visible(output, *used, expected)) return 1;
        } else {
            if (WaitForSingleObject(process, 0) == WAIT_OBJECT_0) {
                if (!exited_at) exited_at = GetTickCount();
                if (GetTickCount() - exited_at >= 1000) return 0;
            }
            Sleep(10);
        }
    }
    return 0;
}

static int send_input(HANDLE pipe, const char *bytes, DWORD length) {
    DWORD sent = 0;
    return WriteFile(pipe, bytes, length, &sent, NULL) && sent == length;
}

int main(int argc, char **argv) {
    if (argc != 2 && argc != 3) return 2;
    HMODULE kernel = GetModuleHandleA("kernel32.dll");
    CreatePseudoConsoleFn create_console = (CreatePseudoConsoleFn)GetProcAddress(kernel, "CreatePseudoConsole");
    ClosePseudoConsoleFn close_console = (ClosePseudoConsoleFn)GetProcAddress(kernel, "ClosePseudoConsole");
    InitAttributesFn init_attributes = (InitAttributesFn)GetProcAddress(kernel, "InitializeProcThreadAttributeList");
    UpdateAttributeFn update_attribute = (UpdateAttributeFn)GetProcAddress(kernel, "UpdateProcThreadAttribute");
    DeleteAttributesFn delete_attributes = (DeleteAttributesFn)GetProcAddress(kernel, "DeleteProcThreadAttributeList");
    if (!create_console || !close_console || !init_attributes || !update_attribute || !delete_attributes) {
        puts("Windows pseudo-console support unavailable");
        return 77;
    }
    HANDLE input_read = NULL, input_write = NULL, output_read = NULL, output_write = NULL;
    PseudoConsole console = NULL;
    PROCESS_INFORMATION process = {0};
    ExtendedStartupInfo startup = {0};
    void *attributes = NULL;
    int attributes_initialized = 0, status = 1;
    const char *stage = "create pipes";
    char output[16384] = {0};
    size_t used = 0;
    SIZE_T size = 0;
    HRESULT console_result = 0;
    if (!CreatePipe(&input_read, &input_write, NULL, 0) ||
        !CreatePipe(&output_read, &output_write, NULL, 0))
        goto cleanup;
    stage = "create pseudo-console";
    console_result = create_console((COORD){80, 25}, input_read, output_write, 0, &console);
    if (console_result != 0)
        goto cleanup;
    stage = "initialize attributes";
    init_attributes(NULL, 1, 0, &size);
    attributes = malloc(size);
    if (!attributes || !init_attributes(attributes, 1, 0, &size))
        goto cleanup;
    attributes_initialized = 1;
    stage = "set pseudo-console attribute";
    if (!update_attribute(attributes, 0, 0x00020016, console, sizeof(console), NULL, NULL))
        goto cleanup;
    startup.startup.cb = sizeof(startup);
    startup.attributes = attributes;
    stage = "create child";
    if (!CreateProcessA(argv[1], NULL, NULL, NULL, FALSE, 0x00080000, NULL, NULL,
                        &startup.startup, &process))
        goto cleanup;
    CloseHandle(input_read); input_read = NULL;
    CloseHandle(output_write); output_write = NULL;
    if (argc == 3 && !strcmp(argv[2], "cancel")) {
        stage = "cancel pending terminal read";
        if (!wait_for(output_read, process.hProcess, output, &used, "cancelled")) goto cleanup;
        goto exited;
    }
    stage = "receive prompt";
    if (!wait_for(output_read, process.hProcess, output, &used, "PROMPT>")) goto cleanup;
    stage = "send Unicode input";
    if (!send_input(input_write, "H\xc3\xa9 \xf0\x9f\x98\x80\r", 9)) goto cleanup;
    stage = "receive Unicode result";
    if (!wait_for(output_read, process.hProcess, output, &used, "RESULT:H\xc3\xa9 \xf0\x9f\x98\x80")) goto cleanup;
    stage = "receive EOF prompt";
    if (!wait_for(output_read, process.hProcess, output, &used, "END>")) goto cleanup;
    stage = "send Ctrl+Z";
    if (argc == 3) {
        if (!send_input(input_write, "last\x1a\r", 6)) goto cleanup;
    } else {
        if (!send_input(input_write, "\x1a\r", 2)) goto cleanup;
    }
    stage = "receive EOF result";
    if (!wait_for(output_read, process.hProcess, output, &used, argc == 3 ? "PART-YES" : "EOF-YES"))
        goto cleanup;
exited:
    if (WaitForSingleObject(process.hProcess, 10000) != WAIT_OBJECT_0)
        goto cleanup;
    DWORD exit_code = 0;
    if (!GetExitCodeProcess(process.hProcess, &exit_code) || exit_code)
        goto cleanup;
    status = 0;
cleanup:
    if (status) {
        fprintf(stderr, "Pseudo-console test failed at %s (Windows error %lu, HRESULT %ld): %s\n",
                stage, GetLastError(), (long)console_result, output);
        if (process.hProcess && WaitForSingleObject(process.hProcess, 0) != WAIT_OBJECT_0) {
            TerminateProcess(process.hProcess, 1);
            WaitForSingleObject(process.hProcess, 5000);
        }
    }
    if (process.hThread) CloseHandle(process.hThread);
    if (process.hProcess) CloseHandle(process.hProcess);
    if (attributes_initialized) delete_attributes(attributes);
    free(attributes);
    if (console) close_console(console);
    if (input_read) CloseHandle(input_read);
    if (input_write) CloseHandle(input_write);
    if (output_read) CloseHandle(output_read);
    if (output_write) CloseHandle(output_write);
    return status;
}
