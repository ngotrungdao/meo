#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winternl.h>
#include <aclapi.h>
#include <stdint.h>
#include <stddef.h>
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
    int published;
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
    NTSTATUS created = NtCreateFile(&stage->root, DELETE | READ_CONTROL | WRITE_DAC |
                                    FILE_READ_ATTRIBUTES | SYNCHRONIZE,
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

int vo4_clang_stage_is_published(const Vo4ClangStage *stage) {
    return stage && stage->published;
}

static int valid_leaf(const wchar_t *name) {
    if (!name || !*name || !wcscmp(name, L".") || !wcscmp(name, L".."))
        return 0;
    for (const wchar_t *p = name; *p; ++p)
        if (*p < 32 || wcschr(L"\\/:*?\"<>|", *p))
            return 0;
    return 1;
}

int vo4_clang_stage_publish(Vo4ClangStage *stage, const wchar_t *name,
                            const wchar_t *const *files, size_t count) {
    HANDLE parent = INVALID_HANDLE_VALUE, token = NULL, *guards = NULL;
    FILE_RENAME_INFO *rename = NULL;
    wchar_t *destination = NULL, *file_path = NULL;
    PSECURITY_DESCRIPTOR parent_sd = NULL, directory_sd = NULL, file_sd = NULL;
    PACL file_acl = NULL;
    BOOL present, defaulted;
    GENERIC_MAPPING mapping = {FILE_GENERIC_READ, FILE_GENERIC_WRITE, FILE_GENERIC_EXECUTE, FILE_ALL_ACCESS};
    const char *step = "prepare";
    DWORD error = ERROR_SUCCESS;
    int ok = 0;
    if (!stage || !stage->root || stage->published || !valid_leaf(name) ||
        (count && !files) || count > SIZE_MAX / sizeof(*guards))
        goto cleanup;
    const wchar_t *leaf = wcsrchr(stage->path, L'\\');
    size_t parent_length = leaf ? (size_t)(leaf - stage->path + 1) : 0;
    size_t name_length = wcslen(name);
    if (!parent_length || parent_length >= 32768 || name_length >= SIZE_MAX / sizeof(wchar_t) ||
        parent_length > SIZE_MAX / sizeof(wchar_t) - name_length - 1)
        goto cleanup;
    size_t path_length = parent_length + name_length;
    if (path_length >= 32768 ||
        path_length >= (MAXDWORD - offsetof(FILE_RENAME_INFO, FileName)) / sizeof(wchar_t))
        goto cleanup;
    destination = malloc((path_length + 1) * sizeof(*destination));
    guards = count ? malloc(count * sizeof(*guards)) : NULL;
    if (guards)
        for (size_t i = 0; i < count; ++i)
            guards[i] = INVALID_HANDLE_VALUE;
    size_t rename_size = offsetof(FILE_RENAME_INFO, FileName) + (path_length + 1) * sizeof(wchar_t);
    rename = malloc(rename_size);
    file_path = malloc(32768 * sizeof(*file_path));
    if (!destination || (count && !guards) || !rename || !file_path)
        goto cleanup;
    memcpy(destination, stage->path, parent_length * sizeof(wchar_t));
    memcpy(destination + parent_length, name, (name_length + 1) * sizeof(wchar_t));
    step = "inspect destination permissions";
    memcpy(file_path, stage->path, parent_length * sizeof(wchar_t));
    file_path[parent_length] = 0;
    parent = CreateFileW(file_path, READ_CONTROL, FILE_SHARE_READ | FILE_SHARE_WRITE,
                         NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (parent == INVALID_HANDLE_VALUE ||
        (error = GetSecurityInfo(parent, SE_FILE_OBJECT,
                                 OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                                 NULL, NULL, NULL, NULL, &parent_sd)) != ERROR_SUCCESS)
        goto cleanup;
    if (!OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &token) &&
        (GetLastError() != ERROR_NO_TOKEN || !OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)))
        goto cleanup;
    if (!CreatePrivateObjectSecurityEx(parent_sd, NULL, &directory_sd, NULL, TRUE,
                                       SEF_DACL_AUTO_INHERIT, token, &mapping) ||
        !CreatePrivateObjectSecurityEx(directory_sd, NULL, &file_sd, NULL, FALSE,
                                       SEF_DACL_AUTO_INHERIT, token, &mapping) ||
        !GetSecurityDescriptorDacl(file_sd, &present, &file_acl, &defaulted) || !present)
        goto cleanup;
    for (size_t i = 0; i < count; ++i)
        if (!valid_leaf(files[i]) || path_length > 32766 || wcslen(files[i]) > 32766 - path_length)
            goto cleanup;
    memset(rename, 0, rename_size);
    rename->FileNameLength = (DWORD)(path_length * sizeof(wchar_t));
    memcpy(rename->FileName, destination, rename->FileNameLength + sizeof(wchar_t));
    step = "rename bundle";
    if (!SetFileInformationByHandle(stage->root, FileRenameInfo, rename, (DWORD)rename_size))
        goto cleanup;
    free(stage->path);
    stage->path = destination;
    destination = NULL;
    /* Keep the directory private until its locked files have their final effective permissions. */
    for (size_t i = 0; i < count; ++i) {
        step = "lock bundle file";
        if (swprintf(file_path, 32768, L"%ls\\%ls", stage->path, files[i]) < 0 ||
            (guards[i] = CreateFileW(file_path, FILE_READ_ATTRIBUTES | READ_CONTROL | WRITE_DAC, FILE_SHARE_READ,
                                     NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL |
                                     FILE_FLAG_OPEN_REPARSE_POINT, NULL)) == INVALID_HANDLE_VALUE)
            goto cleanup;
        BY_HANDLE_FILE_INFORMATION info;
        if (!GetFileInformationByHandle(guards[i], &info) ||
            (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)))
            goto cleanup;
    }
    for (size_t i = 0; i < count; ++i) {
        step = "prepare bundle file permissions";
        error = SetSecurityInfo(guards[i], SE_FILE_OBJECT,
                                DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                                NULL, NULL, file_acl, NULL);
        if (error != ERROR_SUCCESS)
            goto cleanup;
    }
    ACL empty;
    step = "inherit bundle permissions";
    if (!InitializeAcl(&empty, sizeof(empty), ACL_REVISION) ||
        (error = SetSecurityInfo(stage->root, SE_FILE_OBJECT,
                                 DACL_SECURITY_INFORMATION | UNPROTECTED_DACL_SECURITY_INFORMATION,
                                 NULL, NULL, &empty, NULL)) != ERROR_SUCCESS)
        goto cleanup;
    stage->published = 1;
    for (size_t i = 0; i < count; ++i) {
        step = "finalize bundle file inheritance";
        error = SetSecurityInfo(guards[i], SE_FILE_OBJECT,
                                DACL_SECURITY_INFORMATION | UNPROTECTED_DACL_SECURITY_INFORMATION,
                                NULL, NULL, &empty, NULL);
        if (error != ERROR_SUCCESS)
            goto cleanup;
    }
    ok = 1;
cleanup:
    if (guards) {
        for (size_t i = 0; i < count; ++i)
            if (guards[i] != INVALID_HANDLE_VALUE && !CloseHandle(guards[i]))
                ok = 0;
    }
    if (token && !CloseHandle(token))
        ok = 0;
    if (parent != INVALID_HANDLE_VALUE && !CloseHandle(parent))
        ok = 0;
    if (file_sd && !DestroyPrivateObjectSecurity(&file_sd))
        ok = 0;
    if (directory_sd && !DestroyPrivateObjectSecurity(&directory_sd))
        ok = 0;
    if (parent_sd && LocalFree(parent_sd))
        ok = 0;
    if (!ok)
        fprintf(stderr, "cannot securely publish library bundle (%s, Windows error %lu)\n",
                step, error ? error : GetLastError());
    free(file_path);
    free(rename);
    free(guards);
    free(destination);
    return ok;
}

int vo4_clang_stage_release(Vo4ClangStage *stage) {
    if (!stage)
        return 1;
    int ok = 1;
    if (stage->root) {
        FILE_DISPOSITION_INFO disposition = {TRUE};
        if (!stage->published &&
            !SetFileInformationByHandle(stage->root, FileDispositionInfo, &disposition, sizeof(disposition))) {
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
