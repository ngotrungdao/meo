#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static HANDLE live_file;
static HANDLE live_search;
static int registered;
static unsigned find_next_calls;
static unsigned read_calls;
static unsigned save_collisions;

static int fault(const char *name) {
    const char *selected = getenv("VO4_FS_FAULT");
    return selected && !strcmp(selected, name);
}

static void check_file_handles(void) {
    if (live_file) {
        fputs("filesystem handle leaked\n", stderr);
        ExitProcess(97);
    }
    if (live_search) {
        fputs("directory search handle leaked\n", stderr);
        ExitProcess(97);
    }
}

static void register_handle_checks(void) {
    if (!registered) {
        if (atexit(check_file_handles)) ExitProcess(99);
        registered = 1;
    }
}

static HANDLE WINAPI probe_create(LPCWSTR path, DWORD access, DWORD share,
                                  LPSECURITY_ATTRIBUTES security, DWORD creation,
                                  DWORD flags, HANDLE template_file) {
    if (fault("open")) {
        SetLastError(ERROR_ACCESS_DENIED);
        return INVALID_HANDLE_VALUE;
    }
    if (creation == CREATE_NEW && (access & DELETE) &&
        (fault("save-collision-exhaust") || (fault("save-collision") && save_collisions++ < 3))) {
        SetLastError(ERROR_FILE_EXISTS);
        return INVALID_HANDLE_VALUE;
    }
    HANDLE result = CreateFileW(path, access, share, security, creation, flags, template_file);
    if (result != INVALID_HANDLE_VALUE) {
        if (live_file) {
            fputs("unexpected concurrent filesystem handles\n", stderr);
            ExitProcess(97);
        }
        live_file = result;
        register_handle_checks();
    }
    return result;
}

static DWORD WINAPI probe_type(HANDLE handle) {
    if (fault("type") || fault("type-close")) {
        SetLastError(ERROR_ACCESS_DENIED);
        return FILE_TYPE_UNKNOWN;
    }
    if (fault("nonseekable")) {
        SetLastError(ERROR_SUCCESS);
        return FILE_TYPE_PIPE;
    }
    return GetFileType(handle);
}

static BOOL WINAPI probe_info(HANDLE handle, LPBY_HANDLE_FILE_INFORMATION info) {
    if (fault("info")) {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    BOOL result = GetFileInformationByHandle(handle, info);
    if (result && fault("oversize")) {
        info->nFileSizeHigh = 0x80000000u;
        info->nFileSizeLow = 0;
    }
    return result;
}

static BOOL WINAPI probe_mkdir(LPCWSTR path, LPSECURITY_ATTRIBUTES security) {
    if (fault("mkdir")) {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    return CreateDirectoryW(path, security);
}

static BOOL WINAPI probe_remove_file(LPCWSTR path) {
    if (fault("remove")) { SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
    return DeleteFileW(path);
}

static BOOL WINAPI probe_remove_directory(LPCWSTR path) {
    if (fault("rmdir")) { SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
    return RemoveDirectoryW(path);
}

static BOOL WINAPI probe_rename(LPCWSTR from, LPCWSTR to, DWORD flags) {
    if (fault("rename")) { SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
    return MoveFileExW(from, to, flags);
}

typedef BOOL (WINAPI *ProbeSetFileInformation)(HANDLE, int, void *, DWORD);

static BOOL WINAPI probe_set_file_information(HANDLE file, int kind, void *information, DWORD size) {
    if (kind == 3 && (fault("save-rename") || fault("save-rename-close") || fault("save-rename-cleanup"))) {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    if (kind == 4 && fault("save-rename-cleanup")) {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    ProbeSetFileInformation real = (ProbeSetFileInformation)GetProcAddress(
        GetModuleHandleW(L"kernel32.dll"), "SetFileInformationByHandle");
    if (!real) ExitProcess(99);
    return real(file, kind, information, size);
}

static FARPROC WINAPI probe_get_proc_address(HMODULE module, LPCSTR name) {
    if (!strcmp(name, "SetFileInformationByHandle")) {
        if (fault("save-platform")) return NULL;
        return (FARPROC)probe_set_file_information;
    }
    return GetProcAddress(module, name);
}

static HANDLE WINAPI probe_find_first(LPCWSTR path, LPWIN32_FIND_DATAW data) {
    if (fault("list-open")) {
        SetLastError(ERROR_ACCESS_DENIED);
        return INVALID_HANDLE_VALUE;
    }
    if (fault("list-empty")) {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return INVALID_HANDLE_VALUE;
    }
    HANDLE result = FindFirstFileW(path, data);
    if (result != INVALID_HANDLE_VALUE) {
        if (live_search) {
            fputs("unexpected concurrent search handles\n", stderr);
            ExitProcess(97);
        }
        live_search = result;
        register_handle_checks();
    }
    return result;
}

static BOOL WINAPI probe_find_next(HANDLE search, LPWIN32_FIND_DATAW data) {
    if ((fault("list-next") || fault("list-next-close")) && ++find_next_calls == 3) {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    return FindNextFileW(search, data);
}

static BOOL WINAPI probe_find_close(HANDLE search) {
    if (search != live_search) {
        fputs("directory double close or unknown handle\n", stderr);
        ExitProcess(97);
    }
    live_search = NULL;
    BOOL result = FindClose(search);
    if (!result) return FALSE;
    if (fault("list-close") || fault("list-next-close") || fault("encoding-close")) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    return TRUE;
}

static int WINAPI probe_wide_to_multi(UINT code_page, DWORD flags, LPCWCH wide, int wide_length,
                                      LPSTR bytes, int byte_length, LPCCH replacement, LPBOOL used) {
    if (fault("encoding") || fault("encoding-close")) {
        SetLastError(ERROR_NO_UNICODE_TRANSLATION);
        return 0;
    }
    return WideCharToMultiByte(code_page, flags, wide, wide_length, bytes, byte_length, replacement, used);
}

static BOOL WINAPI probe_seek(HANDLE handle, LARGE_INTEGER position,
                              PLARGE_INTEGER result, DWORD method) {
    if (fault("seek")) {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    return SetFilePointerEx(handle, position, result, method);
}

static BOOL WINAPI probe_read(HANDLE handle, LPVOID buffer, DWORD length,
                              LPDWORD count, LPOVERLAPPED overlapped) {
    if (fault("read") || fault("read-close")) {
        if (length) ((unsigned char *)buffer)[0] = 123;
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    if (fault("read-after-first") && ++read_calls == 2) {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    if (fault("short-read") && length > 1)
        length = 1;
    return ReadFile(handle, buffer, length, count, overlapped);
}

static BOOL WINAPI probe_write(HANDLE handle, LPCVOID buffer, DWORD length,
                               LPDWORD count, LPOVERLAPPED overlapped) {
    if (fault("write") || fault("write-close")) {
        DWORD written = 0;
        if (length && (!WriteFile(handle, buffer, 1, &written, overlapped) || written != 1))
            ExitProcess(97);
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    if (fault("short-write") && length > 1)
        return WriteFile(handle, buffer, length - 1, count, overlapped);
    if (fault("zero-write")) {
        *count = 0;
        return TRUE;
    }
    return WriteFile(handle, buffer, length, count, overlapped);
}

static BOOL WINAPI probe_truncate(HANDLE handle) {
    if (fault("truncate")) {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    BOOL result = SetEndOfFile(handle);
    if (result && fault("truncate-close")) {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    return result;
}

static BOOL WINAPI probe_close(HANDLE handle) {
    if (handle != live_file) {
        fputs("filesystem double close or unknown handle\n", stderr);
        ExitProcess(97);
    }
    live_file = NULL;
    BOOL result = CloseHandle(handle);
    if (!result) return FALSE;
    if (fault("close") || fault("read-close") || fault("write-close") || fault("save-rename-close") ||
        fault("type-close") || fault("truncate-close")) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    return TRUE;
}

#define CreateFileW probe_create
#define GetFileType probe_type
#define GetFileInformationByHandle probe_info
#define CreateDirectoryW probe_mkdir
#define DeleteFileW probe_remove_file
#define RemoveDirectoryW probe_remove_directory
#define MoveFileExW probe_rename
#define FindFirstFileW probe_find_first
#define FindNextFileW probe_find_next
#define FindClose probe_find_close
#define WideCharToMultiByte probe_wide_to_multi
#define SetFilePointerEx probe_seek
#define ReadFile probe_read
#define WriteFile probe_write
#define SetEndOfFile probe_truncate
#define CloseHandle probe_close
#define GetProcAddress probe_get_proc_address
#ifdef VO4_FS_DIRECT_PROBE
#define main generated_main
#include "program.c"
#undef main
int main(void) {
    unsigned char storage[1];
    VoNativeBuffer buffer = {0};
    buffer.bytes = storage;
    buffer.length = sizeof(storage);
    const char nul_path[] = {'a', 0, 'b'};
    const char invalid_utf8[] = {(char)0xc0, (char)0xaf};
    VoFileResult nul = vo_file_read_at((VoString){nul_path, sizeof(nul_path), 0}, &buffer, 0);
    VoFileResult invalid = vo_file_read_at((VoString){invalid_utf8, sizeof(invalid_utf8), 0}, &buffer, 0);
    VoFileResult empty = vo_file_read_at((VoString){"", 0, 0}, &buffer, 0);
    VoFileResult write_nul = vo_file_write_at((VoString){nul_path, sizeof(nul_path), 0}, &buffer, 1, 0);
    VoFileResult write_invalid = vo_file_write_at((VoString){invalid_utf8, sizeof(invalid_utf8), 0}, &buffer, 1, 0);
    VoFileResult write_empty = vo_file_write_at((VoString){"", 0, 0}, &buffer, 0, 0);
    VoFileResult text_nul = vo_file_write_text((VoString){nul_path, sizeof(nul_path), 0}, (VoString){0});
    VoFileResult text_invalid = vo_file_write_text((VoString){invalid_utf8, sizeof(invalid_utf8), 0}, (VoString){0});
    VoFileResult text_empty = vo_file_write_text((VoString){"", 0, 0}, (VoString){0});
    VoFileResult create_nul = vo_file_create((VoString){nul_path, sizeof(nul_path), 0});
    VoFileResult create_invalid = vo_file_create((VoString){invalid_utf8, sizeof(invalid_utf8), 0});
    VoFileResult create_empty = vo_file_create((VoString){"", 0, 0});
    VoFileResult truncate_nul = vo_file_truncate((VoString){nul_path, sizeof(nul_path), 0}, 0);
    VoFileResult truncate_invalid = vo_file_truncate((VoString){invalid_utf8, sizeof(invalid_utf8), 0}, 0);
    VoFileResult truncate_empty = vo_file_truncate((VoString){"", 0, 0}, 0);
    if (!nul.operation || strcmp(nul.operation, "path") || nul.code != ERROR_INVALID_NAME ||
        !invalid.operation || strcmp(invalid.operation, "path") || invalid.code != ERROR_NO_UNICODE_TRANSLATION ||
        !empty.operation || strcmp(empty.operation, "path") || empty.code != ERROR_INVALID_NAME ||
        !write_nul.operation || strcmp(write_nul.operation, "path") || write_nul.code != ERROR_INVALID_NAME ||
        !write_invalid.operation || strcmp(write_invalid.operation, "path") ||
            write_invalid.code != ERROR_NO_UNICODE_TRANSLATION ||
        !write_empty.operation || strcmp(write_empty.operation, "path") || write_empty.code != ERROR_INVALID_NAME ||
        !text_nul.operation || strcmp(text_nul.operation, "path") || text_nul.code != ERROR_INVALID_NAME ||
        !text_invalid.operation || strcmp(text_invalid.operation, "path") || text_invalid.code != ERROR_NO_UNICODE_TRANSLATION ||
        !text_empty.operation || strcmp(text_empty.operation, "path") || text_empty.code != ERROR_INVALID_NAME ||
        !create_nul.operation || strcmp(create_nul.operation, "path") || create_nul.code != ERROR_INVALID_NAME ||
        !create_invalid.operation || strcmp(create_invalid.operation, "path") || create_invalid.code != ERROR_NO_UNICODE_TRANSLATION ||
        !create_empty.operation || strcmp(create_empty.operation, "path") || create_empty.code != ERROR_INVALID_NAME ||
        !truncate_nul.operation || strcmp(truncate_nul.operation, "path") || truncate_nul.code != ERROR_INVALID_NAME ||
        !truncate_invalid.operation || strcmp(truncate_invalid.operation, "path") || truncate_invalid.code != ERROR_NO_UNICODE_TRANSLATION ||
        !truncate_empty.operation || strcmp(truncate_empty.operation, "path") || truncate_empty.code != ERROR_INVALID_NAME)
        return 1;
    return 0;
}
#else
#include "allocation_probe.c"
#endif
