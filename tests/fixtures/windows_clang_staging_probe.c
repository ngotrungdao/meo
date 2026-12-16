#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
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

static int matching_dacl(const wchar_t *first, const wchar_t *second) {
    HANDLE a = INVALID_HANDLE_VALUE, b = INVALID_HANDLE_VALUE;
    PSECURITY_DESCRIPTOR first_sd = NULL, second_sd = NULL;
    PACL first_acl = NULL, second_acl = NULL;
    SECURITY_DESCRIPTOR_CONTROL first_control, second_control;
    DWORD revision;
    ACL_SIZE_INFORMATION first_size, second_size;
    int ok = 0;
    a = CreateFileW(first, READ_CONTROL, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    b = CreateFileW(second, READ_CONTROL, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (a == INVALID_HANDLE_VALUE || b == INVALID_HANDLE_VALUE ||
        GetSecurityInfo(a, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL,
                        &first_acl, NULL, &first_sd) != ERROR_SUCCESS ||
        GetSecurityInfo(b, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL,
                        &second_acl, NULL, &second_sd) != ERROR_SUCCESS ||
        !first_acl || !second_acl ||
        !GetSecurityDescriptorControl(first_sd, &first_control, &revision) ||
        !GetSecurityDescriptorControl(second_sd, &second_control, &revision) ||
        ((first_control ^ second_control) & SE_DACL_PROTECTED) ||
        !GetAclInformation(first_acl, &first_size, sizeof(first_size), AclSizeInformation) ||
        !GetAclInformation(second_acl, &second_size, sizeof(second_size), AclSizeInformation) ||
        first_size.AceCount != second_size.AceCount)
        goto cleanup;
    for (DWORD i = 0; i < first_size.AceCount; ++i) {
        ACE_HEADER *first_ace, *second_ace;
        if (!GetAce(first_acl, i, (void **)&first_ace) || !GetAce(second_acl, i, (void **)&second_ace) ||
            first_ace->AceSize != second_ace->AceSize ||
            memcmp(first_ace, second_ace, first_ace->AceSize))
            goto cleanup;
    }
    ok = 1;
cleanup:
    if (first_sd && LocalFree(first_sd))
        ok = 0;
    if (second_sd && LocalFree(second_sd))
        ok = 0;
    if (a != INVALID_HANDLE_VALUE && !CloseHandle(a))
        ok = 0;
    if (b != INVALID_HANDLE_VALUE && !CloseHandle(b))
        ok = 0;
    return ok;
}

static int publish_probe(const wchar_t *parent) {
    Vo4ClangStage *stage = NULL;
    wchar_t reference[32768], reference_file[32768], staged_file[32768], published_file[32768];
    const wchar_t *files[] = {L"library.dll"};
    HANDLE file = INVALID_HANDLE_VALUE;
    int ok = parent && swprintf(reference, 32768, L"%ls\\reference", parent) >= 0 &&
             swprintf(reference_file, 32768, L"%ls\\library.dll", reference) >= 0 &&
             CreateDirectoryW(reference, NULL) && vo4_clang_stage_create_in(parent, &stage) &&
             swprintf(staged_file, 32768, L"%ls\\library.dll", vo4_clang_stage_path(stage)) >= 0;
    if (ok) {
        file = CreateFileW(reference_file, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        ok = file != INVALID_HANDLE_VALUE && CloseHandle(file);
        file = INVALID_HANDLE_VALUE;
    }
    if (ok) {
        file = CreateFileW(staged_file, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        ok = file != INVALID_HANDLE_VALUE && CloseHandle(file);
        file = INVALID_HANDLE_VALUE;
    }
    if (ok)
        ok = vo4_clang_stage_publish(stage, L"published.vo4lib", files, 1);
    if (ok) {
        int path_ok = swprintf(published_file, 32768, L"%ls\\library.dll", vo4_clang_stage_path(stage)) >= 0;
        int directory_ok = matching_dacl(reference, vo4_clang_stage_path(stage));
        int file_ok = path_ok && matching_dacl(reference_file, published_file);
        ok = path_ok && directory_ok && file_ok;
        if (!ok)
            fprintf(stderr, "directory ACL matches=%d, file ACL matches=%d\n", directory_ok, file_ok);
    }
    if (!ok)
        fputs("published bundle permissions differ from normal inheritance\n", stderr);
    if (!vo4_clang_stage_release(stage))
        ok = 0;
    return ok;
}

static int collision_probe(const wchar_t *parent) {
    Vo4ClangStage *stage = NULL;
    wchar_t existing[32768], marker[32768], staged[32768] = L"";
    const wchar_t *files[] = {L"library.dll"};
    int ok = parent && swprintf(existing, 32768, L"%ls\\collision.vo4lib", parent) >= 0 &&
             swprintf(marker, 32768, L"%ls\\marker", existing) >= 0 &&
             CreateDirectoryW(existing, NULL) && vo4_clang_stage_create_in(parent, &stage) &&
             swprintf(staged, 32768, L"%ls\\library.dll", vo4_clang_stage_path(stage)) >= 0;
    HANDLE file = INVALID_HANDLE_VALUE;
    if (ok) {
        file = CreateFileW(marker, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        ok = file != INVALID_HANDLE_VALUE && CloseHandle(file);
    }
    if (ok) {
        file = CreateFileW(staged, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        ok = file != INVALID_HANDLE_VALUE && CloseHandle(file);
    }
    if (ok)
        ok = !vo4_clang_stage_publish(stage, L"collision.vo4lib", files, 1) &&
             !vo4_clang_stage_is_published(stage) && GetFileAttributesW(marker) != INVALID_FILE_ATTRIBUTES;
    if (*staged && !DeleteFileW(staged) && GetLastError() != ERROR_FILE_NOT_FOUND)
        ok = 0;
    if (!vo4_clang_stage_release(stage))
        ok = 0;
    if (!ok)
        fputs("bundle collision did not preserve the previous directory\n", stderr);
    return ok;
}

static int custom_acl_probe(const wchar_t *parent) {
    wchar_t path[32768];
    PSECURITY_DESCRIPTOR descriptor = NULL;
    SECURITY_ATTRIBUTES attributes = {sizeof(attributes), NULL, FALSE};
    int ok = parent && swprintf(path, 32768, L"%ls\\custom", parent) >= 0 &&
             ConvertStringSecurityDescriptorToSecurityDescriptorW(
                 L"D:P(D;OICI;GW;;;BG)(A;OICI;FA;;;OW)(A;OICI;GR;;;WD)(A;OICI;FA;;;SY)",
                 SDDL_REVISION_1, &descriptor, NULL);
    attributes.lpSecurityDescriptor = descriptor;
    if (ok)
        ok = CreateDirectoryW(path, &attributes) && publish_probe(path);
    if (descriptor && LocalFree(descriptor))
        ok = 0;
    return ok;
}

int main(int argc, char **argv) {
    Vo4ClangStage *stage = NULL;
    const wchar_t *parent = _wgetenv(L"VO4_TEST_STAGE_PARENT");
    if (argc == 2 && !strcmp(argv[1], "--publish"))
        return publish_probe(parent) ? 0 : 1;
    if (argc == 2 && !strcmp(argv[1], "--collision"))
        return collision_probe(parent) ? 0 : 1;
    if (argc == 2 && !strcmp(argv[1], "--publish-custom"))
        return custom_acl_probe(parent) ? 0 : 1;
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
