#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winternl.h>
#include <aclapi.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "clang_staging.h"
#include "../../toolchain/clang_windows.h"

struct Vo4ClangStage {
    wchar_t *path;
    HANDLE root, *ancestors;
    size_t ancestor_count;
};

static int same_file(HANDLE first, HANDLE second) {
    BY_HANDLE_FILE_INFORMATION a, b;
    return GetFileInformationByHandle(first, &a) && GetFileInformationByHandle(second, &b) &&
           (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
           (b.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
           !(b.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
           (a.nFileIndexHigh || a.nFileIndexLow) &&
           a.dwVolumeSerialNumber == b.dwVolumeSerialNumber &&
           a.nFileIndexHigh == b.nFileIndexHigh && a.nFileIndexLow == b.nFileIndexLow;
}

static size_t path_root_length(const wchar_t *path) {
    if (wcslen(path) < 7 || wcsncmp(path, L"\\\\?\\", 4))
        return 0;
    if (!_wcsnicmp(path + 4, L"UNC\\", 4)) {
        const wchar_t *server = wcschr(path + 8, L'\\');
        const wchar_t *share = server ? wcschr(server + 1, L'\\') : NULL;
        return server && server != path + 8 && share && share != server + 1 ? (size_t)(share - path + 1) : 0;
    }
    if (path[4] && path[5] == L':' && path[6] == L'\\')
        return 7;
    const wchar_t *separator = wcschr(path + 4, L'\\');
    return separator && separator != path + 4 ? (size_t)(separator - path + 1) : 0;
}

static int lock_ancestors(Vo4ClangStage *stage, wchar_t *path, HANDLE original) {
    size_t length = wcslen(path), root = path_root_length(path);
    if (!root || root > length)
        return 0;
    while (length > root && path[length - 1] == L'\\')
        path[--length] = 0;
    size_t count = 1;
    for (size_t i = root; i < length; ++i)
        if (path[i] == L'\\')
            ++count;
    if (length > root)
        ++count;
    stage->ancestors = calloc(count, sizeof(*stage->ancestors));
    if (!stage->ancestors)
        return 0;
    for (size_t i = root; i <= length; ++i) {
        if (i != root && i != length && path[i] != L'\\')
            continue;
        wchar_t saved = path[i];
        path[i] = 0;
        HANDLE handle = CreateFileW(path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                    NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS |
                                    FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        path[i] = saved;
        if (handle == INVALID_HANDLE_VALUE)
            return 0;
        stage->ancestors[stage->ancestor_count++] = handle;
        BY_HANDLE_FILE_INFORMATION info;
        if (!GetFileInformationByHandle(handle, &info) ||
            !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
            (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
            return 0;
    }
    return stage->ancestor_count && same_file(original, stage->ancestors[stage->ancestor_count - 1]);
}

static int private_security(HANDLE handle, PSID user) {
    PSECURITY_DESCRIPTOR descriptor = NULL;
    PACL dacl = NULL;
    PSID owner = NULL;
    DWORD status = GetSecurityInfo(handle, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                                   &owner, NULL, &dacl, NULL, &descriptor);
    SECURITY_DESCRIPTOR_CONTROL control;
    DWORD revision;
    ACL_SIZE_INFORMATION info;
    void *entry = NULL;
    int ok = status == ERROR_SUCCESS && owner && EqualSid(owner, user) && dacl &&
             GetSecurityDescriptorControl(descriptor, &control, &revision) && (control & SE_DACL_PROTECTED) &&
             GetAclInformation(dacl, &info, sizeof(info), AclSizeInformation) && info.AceCount == 1 &&
             GetAce(dacl, 0, &entry);
    if (ok) {
        ACCESS_ALLOWED_ACE *ace = entry;
        ok = ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE &&
             ace->Header.AceFlags == (OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE) &&
             ace->Mask == FILE_ALL_ACCESS && IsValidSid(&ace->SidStart) && EqualSid(&ace->SidStart, user);
    }
    if (descriptor && LocalFree(descriptor))
        ok = 0;
    return ok;
}

int vo4_clang_stage_create_in(const wchar_t *directory, Vo4ClangStage **result) {
    if (!result || !directory || !*directory) {
        fputs("invalid private staging output\n", stderr);
        return 0;
    }
    *result = NULL;
    Vo4ClangStage *stage = calloc(1, sizeof(*stage));
    HANDLE temp = INVALID_HANDLE_VALUE, token = NULL;
    TOKEN_USER *token_user = NULL;
    ACL *acl = NULL;
    wchar_t resolved[32768];
    int ok = 0;
    if (!stage)
        goto cleanup;
    temp = CreateFileW(directory, FILE_ADD_SUBDIRECTORY | FILE_TRAVERSE | FILE_READ_ATTRIBUTES,
                       FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                       FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (temp == INVALID_HANDLE_VALUE)
        goto cleanup;
    DWORD size = GetFinalPathNameByHandleW(temp, resolved, 32768, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (!size || size >= 32768 || !lock_ancestors(stage, resolved, temp))
        goto cleanup;
    if (!OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &token)) {
        if (GetLastError() != ERROR_NO_TOKEN || !OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
            goto cleanup;
    }
    size = 0;
    if (GetTokenInformation(token, TokenUser, NULL, 0, &size) || GetLastError() != ERROR_INSUFFICIENT_BUFFER ||
        !size || !(token_user = malloc(size)) ||
        !GetTokenInformation(token, TokenUser, token_user, size, &size) || !IsValidSid(token_user->User.Sid))
        goto cleanup;
    DWORD sid_size = GetLengthSid(token_user->User.Sid);
    if (sid_size > MAXDWORD - sizeof(ACL) - sizeof(ACCESS_ALLOWED_ACE))
        goto cleanup;
    DWORD acl_size = sizeof(ACL) + sizeof(ACCESS_ALLOWED_ACE) - sizeof(DWORD) + sid_size;
    acl = malloc(acl_size);
    SECURITY_DESCRIPTOR descriptor;
    if (!acl || !InitializeAcl(acl, acl_size, ACL_REVISION) ||
        !AddAccessAllowedAceEx(acl, ACL_REVISION, OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE,
                               FILE_ALL_ACCESS, token_user->User.Sid) ||
        !InitializeSecurityDescriptor(&descriptor, SECURITY_DESCRIPTOR_REVISION) ||
        !SetSecurityDescriptorOwner(&descriptor, token_user->User.Sid, FALSE) ||
        !SetSecurityDescriptorDacl(&descriptor, TRUE, acl, FALSE) ||
        !SetSecurityDescriptorControl(&descriptor, SE_DACL_PROTECTED, SE_DACL_PROTECTED))
        goto cleanup;
    unsigned char random[32];
    char prefix[128];
    if (!vo4_windows_clang_witness_marker(random, prefix, sizeof(prefix)))
        goto cleanup;
    static const wchar_t digits[] = L"0123456789abcdef";
    wchar_t name[37] = L"vo4-";
    for (size_t i = 0; i < 16; ++i) {
        name[4 + i * 2] = digits[random[i] >> 4];
        name[5 + i * 2] = digits[random[i] & 15];
    }
    name[36] = 0;
    size_t parent_length = wcslen(resolved), name_length = wcslen(name);
    if (parent_length > SIZE_MAX / sizeof(wchar_t) - name_length - 2)
        goto cleanup;
    stage->path = malloc((parent_length + name_length + 2) * sizeof(*stage->path));
    if (!stage->path)
        goto cleanup;
    wcscpy(stage->path, resolved);
    if (parent_length && stage->path[parent_length - 1] != L'\\')
        stage->path[parent_length++] = L'\\';
    wcscpy(stage->path + parent_length, name);
    UNICODE_STRING leaf = {(USHORT)(name_length * sizeof(wchar_t)),
                           (USHORT)((name_length + 1) * sizeof(wchar_t)), name};
    OBJECT_ATTRIBUTES attributes;
    InitializeObjectAttributes(&attributes, &leaf, OBJ_CASE_INSENSITIVE, temp, &descriptor);
    IO_STATUS_BLOCK io;
    NTSTATUS created = NtCreateFile(&stage->root, DELETE | READ_CONTROL | FILE_READ_ATTRIBUTES | SYNCHRONIZE,
                                    &attributes, &io, NULL, FILE_ATTRIBUTE_DIRECTORY,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_CREATE,
                                    FILE_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0);
    if (created < 0) {
        stage->root = NULL;
        fprintf(stderr, "cannot create private staging directory (NT status 0x%08lx)\n",
                (unsigned long)created);
        goto cleanup;
    }
    if (!private_security(stage->root, token_user->User.Sid))
        goto cleanup;
    *result = stage;
    stage = NULL;
    ok = 1;
cleanup:
    if (temp != INVALID_HANDLE_VALUE && !CloseHandle(temp))
        ok = 0;
    if (token && !CloseHandle(token))
        ok = 0;
    free(token_user);
    free(acl);
    if (!vo4_clang_stage_release(stage))
        ok = 0;
    if (!ok) {
        if (*result) {
            vo4_clang_stage_release(*result);
            *result = NULL;
        }
        fputs("could not prepare private Clang staging directory\n", stderr);
    }
    return ok;
}

int vo4_clang_stage_create(Vo4ClangStage **result) {
    wchar_t temporary[32768];
    if (result)
        *result = NULL;
    DWORD size = GetTempPathW(32768, temporary);
    if (!size || size >= 32768) {
        fputs("could not resolve private Clang staging parent\n", stderr);
        return 0;
    }
    return vo4_clang_stage_create_in(temporary, result);
}

const wchar_t *vo4_clang_stage_path(const Vo4ClangStage *stage) {
    return stage ? stage->path : NULL;
}

int vo4_clang_stage_release(Vo4ClangStage *stage) {
    if (!stage)
        return 1;
    int ok = 1;
    if (stage->root) {
        FILE_DISPOSITION_INFO disposition = {TRUE};
        if (!SetFileInformationByHandle(stage->root, FileDispositionInfo, &disposition, sizeof(disposition))) {
            fprintf(stderr, "cannot remove private staging directory (Windows error %lu)\n", GetLastError());
            ok = 0;
        }
        if (!CloseHandle(stage->root)) {
            fputs("cannot close private staging directory\n", stderr);
            ok = 0;
        }
    }
    while (stage->ancestor_count)
        if (!CloseHandle(stage->ancestors[--stage->ancestor_count])) {
            fputs("cannot close private staging parent\n", stderr);
            ok = 0;
        }
    free(stage->ancestors);
    free(stage->path);
    free(stage);
    return ok;
}
