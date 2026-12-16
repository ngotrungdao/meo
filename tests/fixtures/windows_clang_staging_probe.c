#include <windows.h>
#include <aclapi.h>
#include <stdio.h>
#include <stdlib.h>
#include "../../compiler/src/driver/host/windows/clang_staging.h"

static int restricted_write_denied(const wchar_t *path) {
    HANDLE directory = INVALID_HANDLE_VALUE, token = NULL, restricted = NULL, impersonation = NULL;
    PSECURITY_DESCRIPTOR descriptor = NULL;
    unsigned char world[SECURITY_MAX_SID_SIZE];
    DWORD world_size = sizeof(world), granted = 0, privilege_size;
    SID_AND_ATTRIBUTES sid = {world, 0};
    PRIVILEGE_SET privileges;
    BOOL access = FALSE;
    GENERIC_MAPPING mapping = {FILE_GENERIC_READ, FILE_GENERIC_WRITE, FILE_GENERIC_EXECUTE, FILE_ALL_ACCESS};
    int ok = 0;
    directory = CreateFileW(path, READ_CONTROL, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (directory == INVALID_HANDLE_VALUE ||
        GetSecurityInfo(directory, SE_FILE_OBJECT,
                        OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                        NULL, NULL, NULL, NULL, &descriptor) != ERROR_SUCCESS ||
        !CreateWellKnownSid(WinWorldSid, NULL, world, &world_size) ||
        !OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY, &token) ||
        !CreateRestrictedToken(token, 0, 0, NULL, 0, NULL, 1, &sid, &restricted) ||
        !DuplicateToken(restricted, SecurityImpersonation, &impersonation)) {
        fprintf(stderr, "cannot prepare restricted token (Windows error %lu)\n", GetLastError());
        goto cleanup;
    }
    privilege_size = sizeof(privileges);
    if (!AccessCheck(descriptor, impersonation, FILE_ADD_FILE, &mapping, &privileges,
                     &privilege_size, &granted, &access) || access) {
        fprintf(stderr, "restricted token write check failed (Windows error %lu, access %d)\n",
                GetLastError(), access);
        goto cleanup;
    }
    privilege_size = sizeof(privileges);
    if (!AccessCheck(descriptor, impersonation, DELETE, &mapping, &privileges,
                     &privilege_size, &granted, &access) || access) {
        fprintf(stderr, "restricted token delete check failed (Windows error %lu, access %d)\n",
                GetLastError(), access);
        goto cleanup;
    }
    ok = 1;
cleanup:
    if (descriptor && LocalFree(descriptor))
        ok = 0;
    if (impersonation && !CloseHandle(impersonation))
        ok = 0;
    if (restricted && !CloseHandle(restricted))
        ok = 0;
    if (token && !CloseHandle(token))
        ok = 0;
    if (directory != INVALID_HANDLE_VALUE && !CloseHandle(directory))
        ok = 0;
    return ok;
}

int main(void) {
    Vo4ClangStage *stage = NULL;
    const wchar_t *parent = _wgetenv(L"VO4_TEST_STAGE_PARENT");
    if (!(parent ? vo4_clang_stage_create_in(parent, &stage) : vo4_clang_stage_create(&stage)))
        return 1;
    const wchar_t *path = vo4_clang_stage_path(stage);
    int bytes = restricted_write_denied(path) ?
                WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, path, -1, NULL, 0, NULL, NULL) : 0;
    char *utf8 = bytes ? malloc((size_t)bytes) : NULL;
    int ok = utf8 && WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, path, -1, utf8, bytes, NULL, NULL);
    if (ok) {
        puts(utf8);
        fflush(stdout);
        ok = getchar() != EOF;
    }
    free(utf8);
    if (!vo4_clang_stage_release(stage))
        ok = 0;
    return ok ? 0 : 1;
}
