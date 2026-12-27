#define _DARWIN_C_SOURCE 1
#include "native_macos_link.h"
#include "native_macos_signals.h"
#include "native_macos_framework.h"
#include <limits.h>
#include <sys/event.h>
#include <mach-o/dyld.h>

typedef struct {
    int fd;
    char argument[32];
    char *stub;
    const unsigned char *data;
    size_t size;
    struct stat identity;
} MacCheckedInput;

static int mac_check_input(const MacCheckedInput *input, const char *name) {
    struct stat st;
    if (fstat(input->fd, &st) || st.st_dev != input->identity.st_dev ||
        st.st_ino != input->identity.st_ino ||
        st.st_mtimespec.tv_sec != input->identity.st_mtimespec.tv_sec ||
        st.st_mtimespec.tv_nsec != input->identity.st_mtimespec.tv_nsec ||
        st.st_ctimespec.tv_sec != input->identity.st_ctimespec.tv_sec ||
        st.st_ctimespec.tv_nsec != input->identity.st_ctimespec.tv_nsec || st.st_nlink != (name ? 1 : 0) ||
        (st.st_mode & 0222) || st.st_size < 0 || (uintmax_t)st.st_size != input->size)
        return 0;
    if (name && (lstat(name, &st) || st.st_dev != input->identity.st_dev ||
                 st.st_ino != input->identity.st_ino || !S_ISREG(st.st_mode))) return 0;
    size_t pos = 0;
    while (pos < input->size) {
        unsigned char block[16384];
        size_t n = input->size - pos;
        ssize_t got = pread(input->fd, block, n < sizeof block ? n : sizeof block, (off_t)pos);
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0 || memcmp(block, input->data + pos, (size_t)got)) return 0;
        pos += (size_t)got;
    }
    return 1;
}

/* Apple's linker maps regular files. Create without write permission,
   open the reader while the file is empty, and unlink before writing
   objects/archives. TAPI needs the generated SDK stub to remain named. */
static int mac_stage_input(MacCheckedInput *input, const unsigned char *data, size_t size,
                            const char *directory, int queue, char *stub) {
    char path[PATH_MAX];
    int length = snprintf(path, sizeof path, "%s/%08x%08x%s", directory,
                          arc4random(), arc4random(), stub ? ".tbd" : ".o");
    if (length < 0 || (size_t)length >= sizeof path) return 0;
    int writer = open(path, O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC | O_NOFOLLOW, 0400);
    if (writer < 0) return 0;
    struct stat st;
    int ok = 0, named = 1;
    input->fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (input->fd < 0 || fstat(writer, &st) || fstat(input->fd, &input->identity) ||
        !S_ISREG(st.st_mode) || st.st_nlink != 1 || st.st_size || (st.st_mode & 0222) ||
        st.st_ino != input->identity.st_ino || st.st_dev != input->identity.st_dev) goto done;
    if (!stub) {
        if (unlink(path)) goto done;
        named = 0;
        if (fstat(writer, &st) || st.st_nlink) goto done;
    }
    size_t pos = 0;
    while (pos < size) {
        if (meo_macos_archive_interrupted()) goto done;
        size_t n = size - pos;
        ssize_t w = write(writer, data + pos, n < 1048576 ? n : 1048576);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) goto done;
        pos += (size_t)w;
    }
    ok = 1;
done:
    if (close(writer)) ok = 0;
    if (named) {
        if (ok && stub) strcpy(stub, path);
        else if (unlink(path)) fputs("could not remove partial macOS input\n", stderr);
    }
    if (!ok) return 0;
    input->data = data;
    input->size = size;
    /* Byte comparison alone would miss a write followed by restoration. */
    struct kevent event;
    EV_SET(&event, input->fd, EVFILT_VNODE, EV_ADD | EV_CLEAR,
           NOTE_WRITE | NOTE_EXTEND | NOTE_LINK | NOTE_RENAME | NOTE_DELETE | NOTE_REVOKE, 0, NULL);
    /* Reading changes atime (NOTE_ATTRIB) on APFS. Compare mtime and
       ctime separately without treating the linker's own reads as writes. */
    if (kevent(queue, &event, 1, NULL, 0, NULL) || fstat(input->fd, &input->identity) ||
        !mac_check_input(input, stub)) return 0;
    length = snprintf(input->argument, sizeof input->argument, "/dev/fd/%d", input->fd);
    return length > 0 && (size_t)length < sizeof input->argument;
}

static int mac_tool_path(char **args, char path[PATH_MAX], const char *suffix) {
    unsigned char *bytes = NULL;
    size_t length = 0;
    if (!meo_macos_archive_tool(args, NULL, 0, &bytes, &length)) return 0;
    int ok = length > 1 && length <= PATH_MAX && bytes[0] == '/' && bytes[length - 1] == '\n' &&
             !memchr(bytes, 0, length) && !memchr(bytes, '\n', length - 1) &&
             strlen(suffix) <= PATH_MAX - length;
    if (ok) {
        memcpy(path, bytes, length - 1);
        strcpy(path + length - 1, suffix);
    }
    free(bytes);
    return ok;
}

/* An external LLVM installation can have the same trailing path.
   Only the wrapper next to this executable owns our packaged SDK. */
int meo_macos_bundled_sdk(const char *backend, char *sdk, size_t capacity) {
    const char suffix[] = "/llvm/bin/clang";
    size_t n = strlen(backend);
    if (n < sizeof suffix - 1 || strcmp(backend + n - (sizeof suffix - 1), suffix)) return 0;
    char binary[PATH_MAX], resolved[PATH_MAX];
    uint32_t length = sizeof binary;
    if (_NSGetExecutablePath(binary, &length) || !realpath(binary, resolved)) {
        fputs("cannot identify the macOS compiler installation\n", stderr);
        return -1;
    }
    char *leaf = strrchr(resolved, '/');
    if (!leaf) return -1;
    *leaf = 0;
    size_t prefix = n - (sizeof suffix - 1);
    if (strlen(resolved) != prefix || strncmp(resolved, backend, prefix)) return 0;
    int used = snprintf(sdk, capacity, "%s/llvm/sysroot/MacOSX.sdk", resolved);
    if (used < 0 || (size_t)used >= capacity) {
        fputs("macOS SDK path is too long\n", stderr);
        return -1;
    }
    return 1;
}

static int mac_support_inputs(char *backend, unsigned char **runtime, size_t *runtime_size,
                               const char *source, MacSdkStub *sdk, const MeoFramework *frameworks, size_t count) {
    char path[PATH_MAX];
    int bundled = meo_macos_bundled_sdk(backend, path, sizeof path);
    if (bundled < 0) return 0;
    if (!bundled) {
        /* Match the explicit external Clang sysroot. A bad SDKROOT must
           not silently change which SDK supplies the archive imports. */
        const char *selected = getenv("SDKROOT");
        if (selected && *selected) {
            if (*selected != '/' || strlen(selected) >= sizeof path || !strcmp(selected, "/")) {
                fprintf(stderr, "%s: invalid external macOS SDKROOT '%s'\n", source, selected);
                return 0;
            }
            strcpy(path, selected);
        } else {
            char *find[] = {"/usr/bin/xcrun", "--show-sdk-path", NULL};
            if (!mac_tool_path(find, path, "")) return 0;
        }
    }
    if (!meo_macos_system_stub(path, source, sdk)) return 0;
    if (!mac_project_frameworks(path, frameworks, count, sdk + 1)) return 0;
    char *resource[] = {backend, "--print-resource-dir", NULL};
    return mac_tool_path(resource, path, "/lib/darwin/libclang_rt.osx.a") &&
           meo_capture_macos_runtime_archive(path, runtime, runtime_size);
}

/* Capture every translation unit, including anchors. Never feed the
   linker a source path to recompile after the witness collision checks. */
static int mac_compile_inputs(char **argv, size_t first, size_t end,
                                MacNativeStream *objects, size_t *count) {
    char *language = NULL;
    for (size_t i = first; i < end; ++i) {
        if (!strcmp(argv[i], "-x")) {
            if (++i >= end) return 0;
            language = argv[i];
            continue;
        }
        if (argv[i][0] == '-') return 0;
        char *cmd[24] = {argv[0], "-c", "-o", "-"};
        size_t n = 4;
        int assembly = !language && strlen(argv[i]) > 2 && !strcmp(argv[i] + strlen(argv[i]) - 2, ".s");
        for (size_t j = 1; j < first && !assembly; ++j) {
            if (!strcmp(argv[j], "-Xlinker") || !strcmp(argv[j], "-o")) { ++j; continue; }
            if (!strcmp(argv[j], "-dynamiclib")) continue;
            if (n >= 19) return 0;
            cmd[n++] = argv[j];
        }
        if (language) {
            cmd[n++] = "-x";
            cmd[n++] = language;
        }
        cmd[n] = argv[i];
        unsigned char *object = NULL;
        size_t size = 0;
        if (!meo_macos_archive_tool(cmd, NULL, 0, &object, &size)) return 0;
        objects[(*count)++] = (MacNativeStream){object, size, 0};
    }
    return *count != 0;
}

int meo_link_macos_archives(MacNativeSnapshots *snapshots, const char *directory,
                            char **argv, size_t first, size_t end, size_t count,
                            const char *source, const MeoFramework *frameworks, size_t framework_count,
                            int debug, MacStaticArchives **witnesses) {
    MacNativeStream *objects = NULL;
    MacCheckedInput *inputs = NULL;
    int *fds = NULL;
    MacStaticArchives *marked = NULL;
    unsigned char *runtime = NULL;
    char **link = NULL;
    MacSdkStub *sdk = NULL;
    size_t libraries = meo_macos_snapshot_count(snapshots);
    size_t archives = meo_macos_archive_count(snapshots), compiled = 0, total = 0;
    size_t runtime_size = 0;
    int queue = -1, ok = 0;
    *witnesses = NULL;
    MacStreamSignals guard = {0};
    if (!meo_macos_archive_begin(&guard)) return 0;
    /* Reserve one two-level namespace ordinal for libSystem. */
    if (framework_count >= 0xf0 || libraries >= 0xf0 - framework_count) {
        fputs("too many macOS framework and library dependencies\n", stderr);
        goto done;
    }
    size_t sdk_count = framework_count + 1;
    if (first < 3 || first >= end || end > count || count >= SIZE_MAX / sizeof(*objects) ||
        !(objects = calloc(end - first + 1, sizeof(*objects))) ||
        !mac_compile_inputs(argv, first, end, objects, &compiled) ||
        !(sdk = meo_macos_allocate_sdk(snapshots, sdk_count)) ||
        !mac_support_inputs(argv[0], &runtime, &runtime_size, source, sdk, frameworks, framework_count)) goto done;
    for (size_t i = 0; i < sdk_count; ++i) {
        for (size_t j = 0; j < i + libraries; ++j) {
            const char *other = j < libraries ? meo_macos_snapshot_name(snapshots, j) :
                                                sdk[j - libraries].name;
            if (!strcmp(sdk[i].name, other)) {
                fprintf(stderr, "conflicting SDK dependency '%s'\n", other);
                goto done;
            }
        }
    }
    /* Clang's implicit runtime has a universal slice. Include its local
       names in the same collision checks and link only that exact slice. */
    objects[compiled] = (MacNativeStream){runtime, runtime_size, 0};
    if (!meo_prepare_macos_link_inputs(snapshots, objects, compiled + 1, &marked) ||
        archives > SIZE_MAX - compiled - 1 - sdk_count) goto done;
    total = compiled + archives + 1 + sdk_count;
    if (total > SIZE_MAX / sizeof(*inputs) ||
        total > (SIZE_MAX / sizeof(*link) - count - 4) / 2 ||
        !(inputs = calloc(total, sizeof(*inputs)))) goto done;
    for (size_t i = 0; i < total; ++i) inputs[i].fd = -1;
    if (!(fds = malloc(total * sizeof *fds)) ||
        !(link = calloc(count + 2 * total + 4, sizeof(*link))) ||
        (queue = kqueue()) < 0 || fcntl(queue, F_SETFD, FD_CLOEXEC)) goto done;
    size_t n = 0;
    link[n++] = argv[0];
    link[n++] = "-nostdlib";
    link[n++] = "-Wl,-Z,-ignore_auto_link";
    for (size_t i = 1; i < first; ++i) {
        if (!strcmp(argv[i], "-Xlinker") || !strcmp(argv[i], "-o")) {
            link[n++] = argv[i];
            link[n++] = argv[++i];
        } else if (!strcmp(argv[i], "-dynamiclib")) link[n++] = argv[i];
    }
    for (size_t i = 0; i < total; ++i) {
        if (meo_macos_archive_interrupted()) goto done;
        const unsigned char *data;
        size_t size;
        if (i < compiled) {
            data = objects[i].data;
            size = objects[i].size;
        } else if (i < compiled + archives) {
            data = meo_macos_static_archive_data(marked, i - compiled);
            size = meo_macos_static_archive_size(marked, i - compiled);
        } else if (i == compiled + archives) {
            data = runtime;
            size = runtime_size;
        } else {
            const MacSdkStub *stub = sdk + (i - compiled - archives - 1);
            data = stub->data;
            size = stub->size;
            inputs[i].stub = calloc(PATH_MAX, 1);
            if (!inputs[i].stub) goto done;
        }
        if (!mac_stage_input(&inputs[i], data, size, directory, queue, inputs[i].stub)) {
            if (!meo_macos_archive_interrupted())
                fprintf(stderr, "cannot stage checked macOS link input %zu\n", i + 1);
            goto done;
        }
        link[n++] = "-Xlinker";
        link[n++] = inputs[i].argument;
        fds[i] = inputs[i].fd;
    }
    for (size_t i = end; i < count; ++i) link[n++] = argv[i];
    if (!meo_macos_archive_tool(link, fds, total, NULL, NULL)) goto done;
    if (debug) {
        char *dsym[] = {"/usr/bin/dsymutil", argv[first - 1], NULL};
        if (!meo_macos_archive_tool(dsym, fds, total, NULL, NULL)) goto done;
    }
    for (size_t i = 0; i < total; ++i)
        if (!mac_check_input(&inputs[i], inputs[i].stub)) goto done;
    struct kevent event;
    struct timespec now = {0};
    if (kevent(queue, NULL, 0, &event, 1, &now) != 0) {
        fputs("cannot confirm unchanged macOS link inputs\n", stderr);
        goto done;
    }
    ok = 1;
done:
    if (queue >= 0 && close(queue)) ok = 0;
    for (size_t i = 0; inputs && i < total; ++i) {
        if (inputs[i].fd >= 0 && close(inputs[i].fd)) ok = 0;
        if (inputs[i].stub && *inputs[i].stub && unlink(inputs[i].stub)) ok = 0;
        free(inputs[i].stub);
    }
    for (size_t i = 0; i < compiled; ++i) free((void *)objects[i].data);
    free(fds);
    free(inputs);
    free(objects);
    free(runtime);
    free(link);
    if (!meo_macos_archive_end(&guard)) ok = 0;
    if (!ok) {
        fputs("could not link verified macOS static archives\n", stderr);
        meo_release_macos_static_archives(marked);
    } else *witnesses = marked;
    return ok;
}
