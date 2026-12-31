#define _DARWIN_C_SOURCE 1
#define _XOPEN_SOURCE 700
#include "compiler.h"
#include "../common/source_build.h"
#include "../host/linux/unit_ir_posix.h"
#include "../common/cli_options.h"
#include "../host/linux/driver_linux_sources.h"
#include "../host/linux/driver_linux_temp.h"
#include "../host/macos/native_macos_libraries.h"
#include "../host/macos/native_macos_image.h"
#include "../host/macos/native_macos_link.h"
#include "../host/macos/package_macos.h"
#include "../host/macos/debug_session.h"
#include "../host/linux/project_commands_posix.h"
#include "../common/cli_commands.h"
#include "../check/check_command.h"
#include "../lsp/lsp_command.h"
#include "../test/test_command.h"
#include "../toolchain/clang_linux.h"
#include <errno.h>
#include <limits.h>
#include <fcntl.h>
#include <ftw.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

typedef struct {
    const char *destination;
    const char *executable;
    const char *source;
    const char **native_sources;
    size_t native_source_count;
    MacNativeValidation *native;
    int retain_generated;
    int ios_simulator;
    const char *library_header;
    MeoBuildProfile profile;
} MacOutput;

static char *with_extension(const char *path, const char *extension) {
    size_t base = strlen(path) - 4, suffix = strlen(extension);
    if (base > SIZE_MAX - suffix - 1)
        return NULL;
    char *result = malloc(base + suffix + 1);
    if (result) {
        memcpy(result, path, base);
        memcpy(result + base, extension, suffix + 1);
    }
    return result;
}

static char *temporary_path(const char *destination, int *fd) {
    static const char suffix[] = ".meo-XXXXXX";
    size_t length = strlen(destination);
    if (length > SIZE_MAX - sizeof(suffix))
        return NULL;
    char *path = malloc(length + sizeof(suffix));
    if (!path)
        return NULL;
    memcpy(path, destination, length);
    memcpy(path + length, suffix, sizeof(suffix));
    *fd = mkstemp(path);
    if (*fd < 0) {
        free(path);
        return NULL;
    }
    return path;
}

static mode_t output_mode(mode_t desired) {
    mode_t mask = umask(0);
    umask(mask);
    return desired & ~mask;
}

static int remove_temporary(const char *path) {
    if (unlink(path) && errno != ENOENT) {
        fprintf(stderr, "could not remove temporary output '%s': %s\n", path, strerror(errno));
        return 0;
    }
    return 1;
}

static int save_generated(void *context, FILE *generated) {
    MacOutput *output = context;
    int fd = -1, ok = 0;
    char *path = temporary_path(output->destination, &fd);
    FILE *file = path ? fdopen(fd, "wb") : NULL;
    if (!file) {
        if (fd >= 0 && close(fd))
            fputs("could not close temporary C output\n", stderr);
        goto cleanup;
    }
    char buffer[8192];
    size_t count;
    int copied = !fflush(generated) && !fseek(generated, 0, SEEK_SET);
    while (copied && (count = fread(buffer, 1, sizeof(buffer), generated)) != 0)
        if (fwrite(buffer, 1, count, file) != count)
            copied = 0;
    ok = copied && !ferror(generated) && !ferror(file) && !fchmod(fd, output_mode(0666));
    if (fclose(file))
        ok = 0;
    if (ok && rename(path, output->destination))
        ok = 0;
cleanup:
    if (path) {
        if (!ok && !remove_temporary(path))
            ok = 0;
        free(path);
    }
    if (!ok)
        fprintf(stderr, "could not save generated C file '%s'\n", output->destination);
    return ok;
}

static int is_native_image(const char *path, int library) {
#if defined(__aarch64__) || defined(__arm64__)
    const unsigned char cpu[4] = {0x0c, 0, 0, 1};
#elif defined(__x86_64__)
    const unsigned char cpu[4] = {0x07, 0, 0, 1};
#else
    return 0;
#endif
    const unsigned char magic[4] = {0xcf, 0xfa, 0xed, 0xfe};
    const unsigned char kind[4] = {library ? 6 : 2, 0, 0, 0};
    unsigned char header[32];
    struct stat info;
    FILE *file = fopen(path, "rb");
    int ok = file && !fstat(fileno(file), &info) && S_ISREG(info.st_mode) &&
             info.st_size >= (off_t)sizeof(header) &&
             fread(header, 1, sizeof(header), file) == sizeof(header) &&
             !memcmp(header, magic, 4) && !memcmp(header + 4, cpu, 4) &&
             !memcmp(header + 12, kind, 4);
    if (ok) {
        uint32_t count = (uint32_t)header[16] | (uint32_t)header[17] << 8 |
                         (uint32_t)header[18] << 16 | (uint32_t)header[19] << 24;
        uint32_t size = (uint32_t)header[20] | (uint32_t)header[21] << 8 |
                        (uint32_t)header[22] << 16 | (uint32_t)header[23] << 24;
        ok = count && count <= size / 8 && (uint64_t)size <= (uint64_t)info.st_size - sizeof(header);
    }
    if (file && fclose(file))
        ok = 0;
    return ok;
}

static uint32_t read_u32_le(const unsigned char *data) {
    return (uint32_t)data[0] | (uint32_t)data[1] << 8 |
           (uint32_t)data[2] << 16 | (uint32_t)data[3] << 24;
}

static int is_ios_simulator_executable(const char *path) {
    unsigned char header[32];
    struct stat info;
    FILE *file = fopen(path, "rb");
    int ok = file && !fstat(fileno(file), &info) && S_ISREG(info.st_mode) &&
             info.st_size >= (off_t)sizeof(header) &&
             fread(header, 1, sizeof(header), file) == sizeof(header) &&
             read_u32_le(header) == 0xfeedfacfu &&
             read_u32_le(header + 4) == 0x0100000cu &&
             read_u32_le(header + 12) == 2;
    if (ok) {
        uint32_t count = read_u32_le(header + 16);
        uint32_t command_bytes = read_u32_le(header + 20);
        size_t position = sizeof(header), end = position + command_bytes;
        int found_platform = 0;
        ok = count && count <= command_bytes / 8 &&
             (uint64_t)command_bytes <= (uint64_t)info.st_size - sizeof(header);
        for (uint32_t i = 0; ok && i < count; ++i) {
            unsigned char command[24];
            if (end - position < 8 || fseek(file, (long)position, SEEK_SET) ||
                fread(command, 1, 8, file) != 8) {
                ok = 0;
                break;
            }
            uint32_t kind = read_u32_le(command), length = read_u32_le(command + 4);
            if (length < 8 || (length & 7) || length > end - position) {
                ok = 0;
                break;
            }
            if (kind == 0x32) {
                if (found_platform || length < sizeof(command) ||
                    fseek(file, (long)position, SEEK_SET) ||
                    fread(command, 1, sizeof(command), file) != sizeof(command) ||
                    read_u32_le(command + 8) != 7 ||
                    read_u32_le(command + 12) != 0x000f0000u)
                    ok = 0;
                found_platform = 1;
            }
            position += length;
        }
        ok = ok && found_platform && position == end;
    }
    if (file && fclose(file))
        ok = 0;
    return ok;
}

static char *ios_bundle_name(const char *source) {
    const char *base = strrchr(source, '/');
    base = base ? base + 1 : source;
    size_t length = strlen(base);
    if (length >= 4 && !strcmp(base + length - 4, ".meo"))
        length -= 4;
    if (length > 48)
        length = 48;
    char *name = malloc(length + 5);
    if (!name)
        return NULL;
    size_t used = 0;
    if (!length || !((base[0] >= 'A' && base[0] <= 'Z') ||
                     (base[0] >= 'a' && base[0] <= 'z'))) {
        memcpy(name, "app-", 4);
        used = 4;
    }
    for (size_t i = 0; i < length; ++i) {
        unsigned char c = (unsigned char)base[i];
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-')
            name[used++] = (char)(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
        else
            name[used++] = '-';
    }
    while (used && name[used - 1] == '-')
        --used;
    if (!used) {
        memcpy(name, "app", 4);
        return name;
    }
    name[used] = 0;
    return name;
}

static char *append_path(const char *directory, const char *name) {
    size_t directory_length = strlen(directory), name_length = strlen(name);
    if (name_length > SIZE_MAX - 2 || directory_length > SIZE_MAX - name_length - 2)
        return NULL;
    char *path = malloc(directory_length + name_length + 2);
    if (!path)
        return NULL;
    memcpy(path, directory, directory_length);
    path[directory_length] = '/';
    memcpy(path + directory_length + 1, name, name_length + 1);
    return path;
}

static int remove_tree_entry(const char *path, const struct stat *info, int type,
                             struct FTW *state) {
    (void)info;
    (void)type;
    (void)state;
    if (remove(path)) {
        fprintf(stderr, "could not remove temporary app path '%s': %s\n", path, strerror(errno));
        return -1;
    }
    return 0;
}

static int remove_tree(const char *path) {
    if (!nftw(path, remove_tree_entry, 32, FTW_DEPTH | FTW_PHYS) || errno == ENOENT)
        return 1;
    fprintf(stderr, "could not remove app directory '%s': %s\n", path, strerror(errno));
    return 0;
}

static int copy_executable(const char *source, const char *destination) {
    FILE *input = fopen(source, "rb");
    int fd = open(destination, O_WRONLY | O_CREAT | O_EXCL, 0755);
    FILE *output = fd >= 0 ? fdopen(fd, "wb") : NULL;
    int ok = input && output;
    if (!output && fd >= 0 && close(fd))
        fputs("could not close staged app executable\n", stderr);
    if (ok) {
        char buffer[8192];
        size_t count;
        while ((count = fread(buffer, 1, sizeof(buffer), input)) != 0)
            if (fwrite(buffer, 1, count, output) != count) {
                ok = 0;
                break;
            }
        ok = ok && !ferror(input) && !ferror(output) &&
             !fchmod(fileno(output), output_mode(0755));
    }
    if (input && fclose(input))
        ok = 0;
    if (output && fclose(output))
        ok = 0;
    if (!ok) {
        fprintf(stderr, "could not stage iOS app executable '%s'\n", destination);
        remove(destination);
    }
    return ok;
}

static int write_ios_info_plist(const char *path, const char *name) {
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0644);
    FILE *file = fd >= 0 ? fdopen(fd, "wb") : NULL;
    if (!file) {
        int error = errno;
        if (fd >= 0 && close(fd))
            fputs("could not close staged app Info.plist\n", stderr);
        fprintf(stderr, "could not create iOS app Info.plist: %s\n", strerror(error));
        return 0;
    }
    int ok = fprintf(file,
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
        "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
        "<plist version=\"1.0\"><dict>\n"
        "<key>CFBundleExecutable</key><string>%s</string>\n"
        "<key>CFBundleIdentifier</key><string>com.meo.%s</string>\n"
        "<key>CFBundleName</key><string>%s</string>\n"
        "<key>CFBundlePackageType</key><string>APPL</string>\n"
        "<key>CFBundleVersion</key><string>1</string>\n"
        "<key>CFBundleShortVersionString</key><string>1.0</string>\n"
        "<key>CFBundleInfoDictionaryVersion</key><string>6.0</string>\n"
        "<key>MinimumOSVersion</key><string>15.0</string>\n"
        "<key>LSRequiresIPhoneOS</key><true/>\n"
        "<key>CFBundleSupportedPlatforms</key><array><string>iPhoneSimulator</string></array>\n"
        "<key>MEOGeneratedApp</key><true/>\n"
        "</dict></plist>\n", name, name, name) >= 0 &&
        !fchmod(fileno(file), output_mode(0644));
    if (fclose(file))
        ok = 0;
    if (!ok)
        fputs("could not write iOS app Info.plist\n", stderr);
    return ok;
}

static int write_ios_app_host(const char *path) {
    static const char source[] =
        "#import <UIKit/UIKit.h>\n"
        "#include <stdio.h>\n"
        "extern int meo_program_main(void);\n"
        "extern void meo_ios_application_did_become_active(void);\n"
        "extern void meo_ios_application_will_resign_active(void);\n"
        "extern void meo_ios_application_did_enter_background(void);\n"
        "extern void meo_ios_application_will_enter_foreground(void);\n"
        "extern void meo_ios_application_will_terminate(void);\n"
        "@interface MeoApplicationDelegate : UIResponder <UIApplicationDelegate>\n"
        "@end\n"
        "@implementation MeoApplicationDelegate\n"
        "- (BOOL)application:(UIApplication *)application "
        "didFinishLaunchingWithOptions:(NSDictionary *)options {\n"
        "    (void)application; (void)options; (void)meo_program_main(); return YES;\n"
        "}\n"
        "- (void)applicationDidBecomeActive:(UIApplication *)application {\n"
        "    (void)application; meo_ios_application_did_become_active();\n"
        "}\n"
        "- (void)applicationWillResignActive:(UIApplication *)application {\n"
        "    (void)application; meo_ios_application_will_resign_active();\n"
        "}\n"
        "- (void)applicationDidEnterBackground:(UIApplication *)application {\n"
        "    (void)application; meo_ios_application_did_enter_background();\n"
        "}\n"
        "- (void)applicationWillEnterForeground:(UIApplication *)application {\n"
        "    (void)application; meo_ios_application_will_enter_foreground();\n"
        "}\n"
        "- (void)applicationWillTerminate:(UIApplication *)application {\n"
        "    (void)application; meo_ios_application_will_terminate();\n"
        "}\n"
        "@end\n"
        "int main(int argc, char **argv) {\n"
        "    if (setvbuf(stdout, NULL, _IOLBF, 0)) {\n"
        "        fputs(\"MEO could not configure console output\\n\", stderr); return 1;\n"
        "    }\n"
        "    @autoreleasepool {\n"
        "        return UIApplicationMain(argc, argv, nil, "
        "NSStringFromClass([MeoApplicationDelegate class]));\n"
        "    }\n"
        "}\n";
    FILE *file = fopen(path, "wb");
    if (!file) {
        fprintf(stderr, "could not create iOS UIKit host: %s\n", strerror(errno));
        return 0;
    }
    int ok = fwrite(source, 1, sizeof(source) - 1, file) == sizeof(source) - 1;
    if (fclose(file))
        ok = 0;
    if (!ok)
        fputs("could not write iOS UIKit host\n", stderr);
    return ok;
}

static int is_generated_app(const char *path) {
    struct stat info;
    char *plist = append_path(path, "Info.plist");
    FILE *file = NULL;
    char content[4096];
    size_t count = 0;
    int ok = !lstat(path, &info) && S_ISDIR(info.st_mode) && plist &&
             (file = fopen(plist, "rb")) &&
             (count = fread(content, 1, sizeof(content) - 1, file)) > 0;
    if (ok) {
        content[count] = 0;
        ok = strstr(content, "<key>MEOGeneratedApp</key><true/>") != NULL;
    }
    if (file && fclose(file))
        ok = 0;
    free(plist);
    return ok;
}

static int publish_ios_app(const char *binary, const char *destination, const char *source) {
    char *name = ios_bundle_name(source);
    size_t length = strlen(destination);
    char *stage = NULL, *backup = NULL, *executable = NULL, *plist = NULL;
    int staged = 0, backup_reserved = 0, backed_up = 0, published = 0, ok = 0;
    struct stat info;
    if (!name || length > SIZE_MAX - sizeof(".meo-XXXXXX") ||
        length > SIZE_MAX - sizeof(".meo-old-XXXXXX") ||
        !(stage = malloc(length + sizeof(".meo-XXXXXX"))) ||
        !(backup = malloc(length + sizeof(".meo-old-XXXXXX")))) {
        fputs("could not allocate iOS app bundle paths\n", stderr);
        goto cleanup;
    }
    snprintf(stage, length + sizeof(".meo-XXXXXX"), "%s.meo-XXXXXX", destination);
    snprintf(backup, length + sizeof(".meo-old-XXXXXX"), "%s.meo-old-XXXXXX", destination);
    if (!mkdtemp(stage)) {
        fprintf(stderr, "could not stage iOS app bundle: %s\n", strerror(errno));
        goto cleanup;
    }
    staged = 1;
    if (chmod(stage, output_mode(0755)) ||
        !(executable = append_path(stage, name)) ||
        !(plist = append_path(stage, "Info.plist")) ||
        !copy_executable(binary, executable) ||
        !write_ios_info_plist(plist, name))
        goto cleanup;
    if (!lstat(destination, &info)) {
        if (!is_generated_app(destination)) {
            fprintf(stderr, "refusing to replace non-Meo app bundle '%s'\n", destination);
            goto cleanup;
        }
        if (!mkdtemp(backup)) {
            fprintf(stderr, "could not reserve app backup path: %s\n", strerror(errno));
            goto cleanup;
        }
        backup_reserved = 1;
        if (rmdir(backup)) {
            fprintf(stderr, "could not reserve app backup path: %s\n", strerror(errno));
            goto cleanup;
        }
        backup_reserved = 0;
        if (rename(destination, backup)) {
            fprintf(stderr, "could not stage existing app bundle '%s': %s\n",
                    destination, strerror(errno));
            goto cleanup;
        }
        backed_up = 1;
    } else if (errno != ENOENT) {
        fprintf(stderr, "could not inspect app output '%s': %s\n", destination, strerror(errno));
        goto cleanup;
    }
    if (rename(stage, destination)) {
        fprintf(stderr, "could not publish iOS app bundle '%s': %s\n",
                destination, strerror(errno));
        goto cleanup;
    }
    staged = 0;
    published = 1;
    if (backed_up) {
        if (!remove_tree(backup))
            goto cleanup;
        backed_up = 0;
    }
    ok = 1;
cleanup:
    if (!ok && backed_up && !published && rename(backup, destination))
        fprintf(stderr, "could not restore previous app bundle '%s': %s\n",
                destination, strerror(errno));
    if (backup_reserved && !remove_tree(backup))
        ok = 0;
    if (staged && !remove_tree(stage))
        ok = 0;
    if (published && !ok)
        fputs("the new iOS app bundle was published, but cleanup failed\n", stderr);
    free(plist);
    free(executable);
    free(backup);
    free(stage);
    free(name);
    return ok;
}

/* The packaged driver supplies a fixed SDK. With an external compiler the
   caller selects its SDK, and the platform linker resolves framework names. */
static int framework_available(const char *backend, const MeoFramework *request) {
    const char *name = request->name;
    char sdk[PATH_MAX], path[PATH_MAX];
    int bundled = meo_macos_bundled_sdk(backend, sdk, sizeof sdk);
    if (bundled <= 0) return bundled == 0;
    int size = snprintf(path, sizeof path, "%s/System/Library/Frameworks/%s.framework/%s.tbd",
                        sdk, name, name);
    struct stat info;
    if (size > 0 && (size_t)size < sizeof path && !stat(path, &info) && S_ISREG(info.st_mode))
        return 1;
    fprintf(stderr, "%s:%d: native.platform.macos.frameworks: missing SDK framework '%s' (%s)\n",
            request->manifest, request->line, name, path);
    return 0;
}

static int build_executable(void *context) {
    MacOutput *output = context;
    const char *backend = meo_posix_clang_executable();
    const char *sdk = output->ios_simulator ? getenv("MEO_IOS_SIMULATOR_SDK") : NULL;
    int fd = -1, ok = 0, status, created = 0;
    char directory[] = "/tmp/meo-macos-XXXXXX";
    char built[sizeof(directory) + sizeof("/executable")];
    char debug_bundle[sizeof(built) + sizeof(".dSYM")];
    char host_source[sizeof(directory) + sizeof("/ios_app_host.m")];
    char export_list[sizeof(directory) + sizeof("/exports")];
    char import_anchors[sizeof(directory) + sizeof("/native_imports.s")];
    char *path = NULL;
    char *install_name = NULL;
    char *debug_destination = NULL, *debug_stage_dir = NULL;
    char *debug_stage = NULL, *debug_backup = NULL;
    char **arguments = NULL;
    char **deferred_symbols = NULL;
    FILE *input = NULL, *destination = NULL;
    NativeSymbol *exports = NULL;
    int host_created = 0, exports_created = 0, anchors_created = 0;
    int debug_stage_dir_created = 0, debug_backup_moved = 0, debug_published = 0;
    int library = output->library_header != NULL;
    size_t snapshot_count = meo_macos_snapshot_count(output->native->snapshots);
    int deferred = snapshot_count != 0;
    int has_archives = meo_macos_archive_count(output->native->snapshots) != 0;
    MacStaticArchives *witnesses = NULL;
    size_t called_count = 0, header_padding = 0, allocated_symbols = 0;
    char padding_argument[32];
    if (deferred || has_archives) {
        for (NativeSymbol *symbol = meo_macos_snapshot_symbols(output->native->snapshots);
             symbol; symbol = symbol->next)
            if (symbol->called)
                ++called_count;
        for (size_t i = 0; i < snapshot_count; ++i) {
            size_t length = strlen(meo_macos_snapshot_name(output->native->snapshots, i));
            if (length > UINT32_MAX - 32 || header_padding > UINT32_MAX - length - 32) {
                fputs("native library install names are too long\n", stderr);
                goto cleanup;
            }
            header_padding += (24 + length + 1 + 7) & ~(size_t)7;
        }
        snprintf(padding_argument, sizeof(padding_argument), "0x%zx", header_padding);
    }
    if (output->ios_simulator && (!sdk || !*sdk)) {
        fputs("set MEO_IOS_SIMULATOR_SDK to the path from "
              "'xcrun --sdk iphonesimulator --show-sdk-path'\n", stderr);
        goto cleanup;
    }
    if (meo_link_units.count > (SIZE_MAX - output->native_source_count) / 3) goto cleanup;
    size_t source_count = output->native_source_count + 3 * meo_link_units.count;
    if (meo_link_units.framework_count > (SIZE_MAX - source_count) / 2) goto cleanup;
    source_count += 2 * meo_link_units.framework_count;
    if (source_count > SIZE_MAX - 40 ||
        snapshot_count > SIZE_MAX - source_count - 40 ||
        called_count > (SIZE_MAX - snapshot_count - source_count - 40) / 4 ||
        snapshot_count + source_count + 40 + called_count * 4 > SIZE_MAX / sizeof(*arguments) ||
        !(arguments = calloc(snapshot_count + source_count + 40 + called_count * 4,
                             sizeof(*arguments))) ||
        (deferred && called_count && !(deferred_symbols = calloc(called_count, sizeof(*deferred_symbols))))) {
        fputs("could not allocate native linking arguments\n", stderr);
        goto cleanup;
    }
    if (!mkdtemp(directory))
        goto cleanup;
    created = 1;
    snprintf(built, sizeof(built), "%s/executable", directory);
    snprintf(debug_bundle, sizeof(debug_bundle), "%s.dSYM", built);
    if (called_count) {
        snprintf(import_anchors, sizeof(import_anchors), "%s/native_imports.s", directory);
        int anchor_fd = open(import_anchors, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        if (anchor_fd < 0) {
            fputs("could not create native import anchors\n", stderr);
            goto cleanup;
        }
        anchors_created = 1;
        FILE *anchors = fdopen(anchor_fd, "wb");
        if (!anchors) {
            if (close(anchor_fd))
                fputs("could not close native import anchors\n", stderr);
            fputs("could not open native import anchors\n", stderr);
            goto cleanup;
        }
        int written = fputs(".section __DATA,__const\n.p2align 3\n", anchors) != EOF;
        for (NativeSymbol *symbol = meo_macos_snapshot_symbols(output->native->snapshots);
             symbol; symbol = symbol->next) {
            if (!symbol->called)
                continue;
            for (const unsigned char *c = (const unsigned char *)symbol->name; *c; ++c)
                if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') ||
                      (*c >= '0' && *c <= '9') || *c == '_'))
                    written = 0;
            if (written && fprintf(anchors, ".quad \"_%s\"\n", symbol->name) < 0)
                written = 0;
        }
        if (fclose(anchors))
            written = 0;
        if (!written) {
            fputs("could not write native import anchors\n", stderr);
            goto cleanup;
        }
    }
    if (library) {
        FILE *header = fopen(output->library_header, "rb");
        int read = header && native_read_library_exports(header, &exports);
        if (header && fclose(header))
            read = 0;
        if (!read) {
            fputs("could not read macOS library exports\n", stderr);
            goto cleanup;
        }
        const char *basename = strrchr(output->executable, '/');
        basename = basename ? basename + 1 : output->executable;
        size_t length = strlen(basename);
        if (length > SIZE_MAX - sizeof("@rpath/") ||
            !(install_name = malloc(length + sizeof("@rpath/")))) {
            fputs("could not allocate macOS library install name\n", stderr);
            goto cleanup;
        }
        sprintf(install_name, "@rpath/%s", basename);
        for (size_t i = 0; i < snapshot_count; ++i) {
            if (!strcmp(install_name, meo_macos_snapshot_name(output->native->snapshots, i))) {
                fputs("native library install name conflicts with the output library\n", stderr);
                goto cleanup;
            }
        }
        snprintf(export_list, sizeof(export_list), "%s/exports", directory);
        int export_fd = open(export_list, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        if (export_fd < 0) {
            fputs("could not create macOS library export list\n", stderr);
            goto cleanup;
        }
        exports_created = 1;
        FILE *list = fdopen(export_fd, "wb");
        if (!list) {
            fputs("could not open macOS library export list\n", stderr);
            if (close(export_fd))
                fputs("could not close macOS library export list\n", stderr);
            goto cleanup;
        }
        int written = 1;
        for (NativeSymbol *symbol = exports; symbol; symbol = symbol->next)
            if (fprintf(list, "_%s\n", symbol->name) < 0)
                written = 0;
        if (fclose(list))
            written = 0;
        if (!written) {
            fputs("could not write macOS library export list\n", stderr);
            goto cleanup;
        }
    }
    if (output->ios_simulator) {
        snprintf(host_source, sizeof(host_source), "%s/ios_app_host.m", directory);
        host_created = 1;
        if (!write_ios_app_host(host_source))
            goto cleanup;
    }
    size_t n = 0;
    arguments[n++] = (char *)backend;
    arguments[n++] = "-std=c99";
    if (output->profile == MEO_BUILD_PROFILE_DEBUG) {
        arguments[n++] = "-g";
        arguments[n++] = "-O0";
        arguments[n++] = "-DMEO_RUNTIME_VALIDATE";
    }
    if (library) {
        arguments[n++] = "-dynamiclib";
        arguments[n++] = "-DMEO_LIBRARY_RUNTIME";
        arguments[n++] = "-fvisibility=hidden";
        arguments[n++] = "-Xlinker";
        arguments[n++] = "-install_name";
        arguments[n++] = "-Xlinker";
        arguments[n++] = install_name;
        arguments[n++] = "-Xlinker";
        arguments[n++] = "-exported_symbols_list";
        arguments[n++] = "-Xlinker";
        arguments[n++] = export_list;
    }
    if (output->ios_simulator) {
        arguments[n++] = "-target";
        arguments[n++] = "arm64-apple-ios15.0-simulator";
        arguments[n++] = "-isysroot";
        arguments[n++] = (char *)sdk;
        arguments[n++] = "-DMEO_IOS_APP";
    }
    arguments[n++] = "-o";
    arguments[n++] = built;
    size_t first_source = n;
    arguments[n++] = (char *)output->destination;
    if (output->ios_simulator)
        arguments[n++] = host_source;
    if (anchors_created)
        arguments[n++] = import_anchors;
    if (!meo_posix_unit_ir(meo_link_units, arguments, n)) goto cleanup;
    for (size_t i = 0; !has_archives && !output->ios_simulator && i < meo_link_units.framework_count; ++i) {
        if (!framework_available(backend, &meo_link_units.frameworks[i])) goto cleanup;
        arguments[n++] = "-framework";
        arguments[n++] = (char *)meo_link_units.frameworks[i].name;
    }
    for (size_t i = 0; i < meo_link_units.count; ++i) {
        MeoUnitCheck *check = meo_unit_check(meo_link_units, i);
        arguments[n++] = "-x";
        arguments[n++] = check ? "ir" : "c";
        arguments[n++] = check ? check->ir : (char *)meo_link_units.files[i];
    }
    /* Only subsequent source files need extension-based language selection. */
    if (meo_link_units.count && output->native_source_count) {
        arguments[n++] = "-x";
        arguments[n++] = "none";
    }
    for (size_t i = 0; i < output->native_source_count; ++i)
        arguments[n++] = (char *)output->native_sources[i];
    size_t end_source = n;
    if (deferred) {
        arguments[n++] = "-Xlinker";
        arguments[n++] = "-headerpad";
        arguments[n++] = "-Xlinker";
        arguments[n++] = padding_argument;
        for (NativeSymbol *symbol = meo_macos_snapshot_symbols(output->native->snapshots);
             symbol; symbol = symbol->next) {
            if (!symbol->called || symbol->mac_static)
                continue;
            size_t length = strlen(symbol->name);
            if (length > SIZE_MAX - 2 || !(deferred_symbols[allocated_symbols] = malloc(length + 2))) {
                fputs("could not allocate native import name\n", stderr);
                goto cleanup;
            }
            deferred_symbols[allocated_symbols][0] = '_';
            memcpy(deferred_symbols[allocated_symbols] + 1, symbol->name, length + 1);
            arguments[n++] = "-Xlinker";
            arguments[n++] = "-U";
            arguments[n++] = "-Xlinker";
            arguments[n++] = deferred_symbols[allocated_symbols++];
        }
    }
    if (!has_archives) arguments[n++] = "-lm";
    if (output->ios_simulator) {
        arguments[n++] = "-framework";
        arguments[n++] = "UIKit";
        arguments[n++] = "-framework";
        arguments[n++] = "Foundation";
    }
    pid_t child, waited;
    if (has_archives) {
        if (!meo_link_macos_archives(output->native->snapshots, directory, arguments,
                                      first_source, end_source, n,
                                      output->native->manifest_path ? output->native->manifest_path : output->source,
                                      meo_link_units.frameworks, meo_link_units.framework_count,
                                      output->profile == MEO_BUILD_PROFILE_DEBUG, &witnesses))
            goto cleanup;
    } else {
        child = fork();
        if (child < 0)
            goto cleanup;
        if (!child) {
            execvp(backend, arguments);
            fprintf(stderr, "could not start Clang '%s': %s\n", backend, strerror(errno));
            _exit(127);
        }
        do {
            waited = waitpid(child, &status, 0);
        } while (waited < 0 && errno == EINTR);
        if (waited != child || !WIFEXITED(status) || WEXITSTATUS(status)) {
            if (snapshot_count)
                fputs("native linking failed while preparing deferred imports with Clang\n", stderr);
            goto cleanup;
        }
    }
    if (output->ios_simulator ? !is_ios_simulator_executable(built) :
                                !is_native_image(built, library)) {
        fputs(output->ios_simulator ?
              "C backend did not produce an arm64 iOS Simulator executable\n" :
              library ? "C backend did not produce a native macOS library\n" :
              "C backend did not produce a native macOS executable\n", stderr);
        goto cleanup;
    }
    if (deferred) {
        if (!meo_bind_macos_native_image(built, output->native->snapshots, library))
            goto cleanup;
        child = fork();
        if (child < 0) {
            fputs("could not start macOS code signing\n", stderr);
            goto cleanup;
        }
        if (!child) {
            execl("/usr/bin/codesign", "codesign", "--force", "--sign", "-", built, (char *)NULL);
            fprintf(stderr, "could not start macOS code signing: %s\n", strerror(errno));
            _exit(127);
        }
        do {
            waited = waitpid(child, &status, 0);
        } while (waited < 0 && errno == EINTR);
        if (waited != child || !WIFEXITED(status) || WEXITSTATUS(status)) {
            fputs("could not sign macOS native executable\n", stderr);
            goto cleanup;
        }
    }
    if (witnesses && !meo_verify_macos_static_image(built, witnesses, library))
        goto cleanup;
    if ((deferred || has_archives) && !meo_verify_macos_native_image(built, output->native->snapshots, library))
        goto cleanup;
    if (library && !meo_verify_macos_library_exports(built, exports, install_name))
        goto cleanup;
    input = fopen(built, "rb");
    path = temporary_path(output->executable, &fd);
    if (!input || !path)
        goto cleanup;
    destination = fdopen(fd, "wb");
    if (!destination)
        goto cleanup;
    fd = -1;
    char buffer[8192];
    size_t count;
    int copied = 1;
    while ((count = fread(buffer, 1, sizeof(buffer), input)) != 0)
        if (fwrite(buffer, 1, count, destination) != count) {
            copied = 0;
            break;
        }
    if (!copied || ferror(input) || ferror(destination) || fflush(destination) ||
        fchmod(fileno(destination), output_mode(0777)))
        goto cleanup;
    if (fclose(destination)) {
        destination = NULL;
        goto cleanup;
    }
    destination = NULL;
    if (fclose(input)) {
        input = NULL;
        goto cleanup;
    }
    input = NULL;
    if (output->profile == MEO_BUILD_PROFILE_DEBUG && !library && !output->ios_simulator) {
        size_t target_length = strlen(output->executable);
        if (target_length > SIZE_MAX - sizeof(".dSYM") ||
            target_length > SIZE_MAX - sizeof(".meo-dsym-XXXXXX") ||
            !(debug_destination = malloc(target_length + sizeof(".dSYM"))) ||
            !(debug_stage_dir = malloc(target_length + sizeof(".meo-dsym-XXXXXX")))) {
            fputs("could not allocate macOS debug-symbol paths\n", stderr);
            goto cleanup;
        }
        sprintf(debug_destination, "%s.dSYM", output->executable);
        sprintf(debug_stage_dir, "%s.meo-dsym-XXXXXX", output->executable);
        if (!mkdtemp(debug_stage_dir)) {
            fprintf(stderr, "could not create macOS debug-symbol staging directory: %s\n",
                    strerror(errno));
            goto cleanup;
        }
        debug_stage_dir_created = 1;
        const char *debug_base = strrchr(output->executable, '/');
        debug_base = debug_base ? debug_base + 1 : output->executable;
        if (asprintf(&debug_stage, "%s/%s.dSYM", debug_stage_dir, debug_base) < 0) {
            debug_stage = NULL;
            fputs("could not allocate staged macOS dSYM path\n", stderr);
            goto cleanup;
        }
        if (rename(debug_bundle, debug_stage)) {
            if (errno != EXDEV) {
                fprintf(stderr, "could not stage the macOS debug-symbol bundle: %s\n",
                        strerror(errno));
                goto cleanup;
            }
            pid_t copy_child = fork();
            if (copy_child < 0) {
                fputs("could not start copying the macOS debug-symbol bundle\n", stderr);
                goto cleanup;
            }
            if (!copy_child) {
                execl("/bin/cp", "cp", "-R", debug_bundle, debug_stage, (char *)NULL);
                fprintf(stderr, "could not start macOS dSYM copy: %s\n", strerror(errno));
                _exit(127);
            }
            do {
                waited = waitpid(copy_child, &status, 0);
            } while (waited < 0 && errno == EINTR);
            if (waited != copy_child || !WIFEXITED(status) || WEXITSTATUS(status)) {
                fputs("could not copy the macOS debug-symbol bundle\n", stderr);
                goto cleanup;
            }
        }
        if (strcmp(debug_base, "executable")) {
            char *member_old = NULL, *member_new = NULL;
            if (asprintf(&member_old, "%s/Contents/Resources/DWARF/executable", debug_stage) < 0 ||
                asprintf(&member_new, "%s/Contents/Resources/DWARF/%s", debug_stage, debug_base) < 0) {
                free(member_old);
                free(member_new);
                fputs("could not allocate macOS dSYM member paths\n", stderr);
                goto cleanup;
            }
            if (rename(member_old, member_new)) {
                fprintf(stderr, "could not name the macOS dSYM member: %s\n", strerror(errno));
                free(member_old);
                free(member_new);
                goto cleanup;
            }
            free(member_old);
            free(member_new);
        }
    }
    if (!remove_temporary(built))
        goto cleanup;
    if (!remove_tree(debug_bundle))
        goto cleanup;
    if (host_created) {
        if (!remove_temporary(host_source))
            goto cleanup;
        host_created = 0;
    }
    if (exports_created) {
        if (!remove_temporary(export_list))
            goto cleanup;
        exports_created = 0;
    }
    if (anchors_created) {
        if (!remove_temporary(import_anchors))
            goto cleanup;
        anchors_created = 0;
    }
    if (rmdir(directory)) {
        fprintf(stderr, "could not remove temporary compiler directory: %s\n", strerror(errno));
        goto cleanup;
    }
    created = 0;
    if (!meo_release_macos_snapshots(output->native->snapshots)) {
        output->native->snapshots = NULL;
        goto cleanup;
    }
    output->native->snapshots = NULL;
    if (debug_stage) {
        struct stat previous;
        if (!lstat(debug_destination, &previous)) {
            if (asprintf(&debug_backup, "%s/previous.dSYM", debug_stage_dir) < 0) {
                debug_backup = NULL;
                fputs("could not allocate macOS dSYM backup path\n", stderr);
                goto cleanup;
            }
            if (rename(debug_destination, debug_backup)) {
                fprintf(stderr, "could not stage the previous macOS dSYM: %s\n", strerror(errno));
                goto cleanup;
            }
            debug_backup_moved = 1;
        } else if (errno != ENOENT) {
            fprintf(stderr, "could not inspect the previous macOS dSYM: %s\n", strerror(errno));
            goto cleanup;
        }
        if (rename(debug_stage, debug_destination)) {
            fprintf(stderr, "could not publish the macOS dSYM: %s\n", strerror(errno));
            goto cleanup;
        }
        debug_published = 1;
    }
    if (output->ios_simulator) {
        if (!publish_ios_app(path, output->executable, output->source) ||
            !remove_temporary(path))
            goto cleanup;
        free(path);
        path = NULL;
    } else if (rename(path, output->executable)) {
        if (debug_published) {
            if (!remove_tree(debug_destination))
                fputs("could not remove unpublished macOS dSYM\n", stderr);
            debug_published = 0;
            if (debug_backup_moved) {
                if (rename(debug_backup, debug_destination)) {
                    fprintf(stderr, "could not restore the previous macOS dSYM: %s\n",
                            strerror(errno));
                    ok = 0;
                } else {
                    debug_backup_moved = 0;
                }
            }
        }
        goto cleanup;
    }
    if (debug_stage_dir_created) {
        if (!remove_tree(debug_stage_dir))
            ok = 0;
        debug_stage_dir_created = 0;
        debug_backup_moved = 0;
    }
    ok = 1;
cleanup:
    meo_release_macos_static_archives(witnesses);
    if (destination && fclose(destination))
        ok = 0;
    if (input && fclose(input))
        ok = 0;
    if (fd >= 0 && close(fd))
        ok = 0;
    if (path) {
        if (!ok && !remove_temporary(path))
            ok = 0;
        free(path);
    }
    if (created) {
        if (!remove_temporary(built))
            ok = 0;
        if (!remove_tree(debug_bundle))
            ok = 0;
        if (host_created && !remove_temporary(host_source))
            ok = 0;
        if (exports_created && !remove_temporary(export_list))
            ok = 0;
        if (anchors_created && !remove_temporary(import_anchors))
            ok = 0;
        if (rmdir(directory)) {
            fprintf(stderr, "could not remove temporary compiler directory: %s\n", strerror(errno));
            ok = 0;
        }
    }
    if (debug_backup_moved && !debug_published) {
        if (rename(debug_backup, debug_destination)) {
            fprintf(stderr, "could not restore the previous macOS dSYM: %s\n",
                    strerror(errno));
            ok = 0;
        } else {
            debug_backup_moved = 0;
        }
    }
    if (debug_stage_dir_created && !remove_tree(debug_stage_dir))
        ok = 0;
    for (size_t i = 0; i < allocated_symbols; ++i)
        free(deferred_symbols[i]);
    free(deferred_symbols);
    free(arguments);
    native_free_symbols(exports);
    free(install_name);
    free(debug_stage);
    free(debug_backup);
    free(debug_stage_dir);
    free(debug_destination);
    if (!ok)
        fputs(library ? "Clang failed to build the library\n" : output->retain_generated ?
              "Clang failed to build the executable; generated C was retained\n" :
              "Clang failed to build the executable\n", stderr);
    return ok;
}

static int build_package_executable(const char *source, const char *destination,
                                    MacNativeValidation *native, MeoBuildProfile profile) {
    MacOutput output = {source, destination, source, NULL, 0, native, 0, 0, NULL, profile};
    return build_executable(&output);
}

static int build_package_library(const char *source, const char *destination, const char *header,
                                 MacNativeValidation *native) {
    MacOutput output = {source, destination, source, NULL, 0, native, 0, 0, header};
    return build_executable(&output);
}

static int build_package_for_run(void) {
    return meo_build_macos_package(0, 0, NULL, 0, 0, build_package_executable,
                                   build_package_library, 0, MEO_BUILD_PROFILE_NORMAL, NULL);
}

static int build_package_for_debug(void) {
    return meo_build_macos_package(0, 0, NULL, 0, 0, build_package_executable,
                                   build_package_library, 0, MEO_BUILD_PROFILE_DEBUG, NULL);
}

int meo_macos_test_build(const MeoPackageBuildOverride *override) {
    return meo_build_macos_package(0, 0, NULL, 0, 0, build_package_executable,
                                   build_package_library, 0,
                                   MEO_BUILD_PROFILE_NORMAL, override);
}

int main(int argc, char **argv) {
    int emit_only = 0, ios_simulator = 0, count = 0, status = 1, allow_unsafe_snapshots = 0;
    int require_pinned_libraries = 0;
    unsigned disabled = 0;
    MeoCliCommand command = argc > 1 ? meo_cli_command_utf8(argv[1]) : MEO_CLI_COMMAND_COMPILE;
    int info = meo_cli_info(argc, argc > 1 ? argv[1] : "", argc > 2 ? argv[2] : "", meo_posix_probe);
    if (info >= 0) return info;
    if (command == MEO_CLI_COMMAND_PACKAGE)
        return meo_posix_package_command(argc, argv);
    if (command == MEO_CLI_COMMAND_CREATE)
        return meo_posix_create_command(argc, argv);
    if (command == MEO_CLI_COMMAND_RUN)
        return meo_posix_run_command(argc, argv, build_package_for_run);
    if (command == MEO_CLI_COMMAND_DEBUG)
        return meo_macos_debug_command(argc, argv, build_package_for_debug);
    if (command == MEO_CLI_COMMAND_CHECK || command == MEO_CLI_COMMAND_FMT) {
        return meo_check_command(argc, argv);
    }
    if (command == MEO_CLI_COMMAND_LSP)
        return meo_lsp_command(argc, argv);
    if (command == MEO_CLI_COMMAND_TEST)
        return meo_test_command(argc, argv);
    if (command == MEO_CLI_COMMAND_BUILD || command == MEO_CLI_COMMAND_UPDATE) {
        int update = !strcmp(argv[1], "update"), locked = 0, offline = 0, debug = 0;
        const char *target = NULL;
        for (int i = 2; i < argc; ++i) {
            if (!update && meo_cli_option_utf8(argv[i]) == MEO_CLI_OPTION_LOCKED && !locked)
                locked = 1;
            else if (!update && meo_cli_option_utf8(argv[i]) == MEO_CLI_OPTION_DEBUG && !debug)
                debug = 1;
            else if (!update && meo_cli_option_utf8(argv[i]) == MEO_CLI_OPTION_OFFLINE && !offline)
                offline = 1;
            else if (!update && meo_cli_option_utf8(argv[i]) == MEO_CLI_OPTION_NO_WEAK_SETS && !(disabled & MEO_DISABLE_WEAK_SETS))
                disabled |= MEO_DISABLE_WEAK_SETS;
            else if (!update && meo_cli_option_utf8(argv[i]) == MEO_CLI_OPTION_NO_WEAK_MAP_KEYS && !(disabled & MEO_DISABLE_WEAK_MAP_KEYS))
                disabled |= MEO_DISABLE_WEAK_MAP_KEYS;
            else if (!update && meo_cli_option_utf8(argv[i]) == MEO_CLI_OPTION_ALLOW_UNSAFE_MACOS_NATIVE_SNAPSHOTS && !allow_unsafe_snapshots)
                allow_unsafe_snapshots = 1;
            else if (!update && meo_cli_option_utf8(argv[i]) == MEO_CLI_OPTION_REQUIRE_PINNED_NATIVE_LIBRARIES && !require_pinned_libraries)
                require_pinned_libraries = 1;
            else if (update && !target && argv[i][0] != '-')
                target = argv[i];
            else {
                fputs("usage: meo build [--debug] [--locked] [--offline] [--no-weak-sets] [--no-weak-map-keys] "
                      "[--allow-unsafe-macos-native-snapshots] [--require-pinned-native-libraries]\n"
                      "       meo update [dependency.path]\n", stderr);
                return 2;
            }
        }
        if (allow_unsafe_snapshots)
            fputs("warning: unsafe native snapshots have been removed; native dylib builds use deferred linking\n", stderr);
        return meo_build_macos_package(locked, update, target, disabled, require_pinned_libraries,
                                       build_package_executable, build_package_library, 1,
                                       debug ? MEO_BUILD_PROFILE_DEBUG : MEO_BUILD_PROFILE_NORMAL,
                                       NULL);
    }
    const char **inputs = calloc((size_t)argc, sizeof(*inputs));
    const char **headers = calloc((size_t)argc, sizeof(*headers));
    const char **libraries = calloc((size_t)argc, sizeof(*libraries));
    const char **native_sources = calloc((size_t)argc, sizeof(*native_sources));
    size_t header_count = 0, library_count = 0, native_source_count = 0;
    const char *destination = NULL;
    MeoSource *sources = NULL;
    LinuxProjectSources project = {0};
    LinuxSourceFiles files = {0};
    MacNativeValidation native = {0};
    char *c_path = NULL, *exe_path = NULL;
    if (!inputs || !headers || !libraries || !native_sources) {
        fputs("could not allocate compiler arguments\n", stderr);
        goto cleanup;
    }
    for (int i = 1; i < argc; ++i) {
        if (meo_cli_option_utf8(argv[i]) == MEO_CLI_OPTION_EMIT_C && !emit_only)
            emit_only = 1;
        else if (meo_cli_option_utf8(argv[i]) == MEO_CLI_OPTION_NO_WEAK_SETS && !(disabled & MEO_DISABLE_WEAK_SETS))
            disabled |= MEO_DISABLE_WEAK_SETS;
        else if (meo_cli_option_utf8(argv[i]) == MEO_CLI_OPTION_NO_WEAK_MAP_KEYS && !(disabled & MEO_DISABLE_WEAK_MAP_KEYS))
            disabled |= MEO_DISABLE_WEAK_MAP_KEYS;
        else if (meo_cli_option_utf8(argv[i]) == MEO_CLI_OPTION_ALLOW_UNSAFE_MACOS_NATIVE_SNAPSHOTS && !allow_unsafe_snapshots)
            allow_unsafe_snapshots = 1;
        else if (meo_cli_option_utf8(argv[i]) == MEO_CLI_OPTION_REQUIRE_PINNED_NATIVE_LIBRARIES && !require_pinned_libraries)
            require_pinned_libraries = 1;
        else if (meo_cli_option_utf8(argv[i]) == MEO_CLI_OPTION_C_HEADER) {
            if (++i == argc)
                goto usage;
            headers[header_count++] = argv[i];
        } else if (meo_cli_option_utf8(argv[i]) == MEO_CLI_OPTION_NATIVE_LIB) {
            if (++i == argc)
                goto usage;
            libraries[library_count++] = argv[i];
        } else if (meo_cli_option_utf8(argv[i]) == MEO_CLI_OPTION_NATIVE_SOURCE) {
            if (++i == argc)
                goto usage;
            native_sources[native_source_count++] = argv[i];
        } else if (meo_cli_option_utf8(argv[i]) == MEO_CLI_OPTION_TARGET && !ios_simulator) {
            if (++i == argc || strcmp(argv[i], "ios-arm64-simulator"))
                goto usage;
            ios_simulator = 1;
        } else if (argv[i][0] == '-')
            goto usage;
        else
            inputs[count++] = argv[i];
    }
    if (emit_only && ios_simulator)
        goto usage;
    if (require_pinned_libraries && (emit_only || ios_simulator)) {
        fputs("runtime identity pinning cannot be combined with --emit-c or iOS\n",
              stderr);
        status = 2;
        goto cleanup;
    }
    if (native_source_count && !ios_simulator)
        goto usage;
    if (ios_simulator && library_count) {
        fputs("iOS Simulator builds do not yet support native libraries\n", stderr);
        goto cleanup;
    }
    for (size_t i = 0; i < native_source_count; ++i)
        if (!driver_linux_has_extension(native_sources[i], ".m")) {
            fputs("iOS native sources must be Objective-C .m files\n", stderr);
            goto cleanup;
        }
    if (emit_only && count > 1 && driver_linux_has_extension(inputs[count - 1], ".c"))
        destination = inputs[--count];
    if (!count)
        goto usage;
    for (int i = 0; i < count; ++i)
        if (!driver_linux_has_extension(inputs[i], ".meo"))
            goto usage;
    if (!driver_linux_prepare_sources(inputs, (size_t)count, &sources, &project))
        goto cleanup;
    c_path = with_extension(inputs[0], ".c");
    exe_path = emit_only ? NULL :
               with_extension(inputs[0], ios_simulator ? ".app" : "");
    if (!project.root || !c_path || (!emit_only && !exe_path) || !driver_linux_open_source_files(&files)) {
        fputs("could not prepare compiler output\n", stderr);
        goto cleanup;
    }
    native.headers = (LinuxNativeHeaders){headers, header_count};
    native.libraries = libraries;
    native.library_count = library_count;
    if (allow_unsafe_snapshots)
        fputs("warning: unsafe native snapshots have been removed; native dylib builds use deferred linking\n", stderr);
    native.require_pinned_libraries = require_pinned_libraries;
    MacOutput output = {destination ? destination : c_path, exe_path, inputs[0],
                        native_sources, native_source_count, &native, 1, ios_simulator, NULL};
    MeoSourceBuild build = {sources, (size_t)count, files.generated, files.declarations, files.symbols,
                            emit_only, disabled, driver_linux_load_module, &project,
                            emit_only ? meo_validate_macos_native_emit :
                            ios_simulator ? meo_validate_macos_ios_build : meo_validate_macos_native_build,
                            &native,
                            save_generated, build_executable, &output};
    build.target = ios_simulator ? "ios-arm64-simulator" : "macos-arm64";
    build.headers = &native.headers.headers;
    build.header_count = &native.headers.count;
    build.libraries = &native.libraries;
    build.library_count = &native.library_count;
    if (driver_run_source_build(&build))
        status = 0;
    goto cleanup;
usage:
    fputs("usage: meo [--emit-c] [--target ios-arm64-simulator] [--c-header path] "
          "[--native-lib path] [--native-source file.m] [--no-weak-sets] "
          "[--no-weak-map-keys] [--allow-unsafe-macos-native-snapshots] [--require-pinned-native-libraries] "
          "source.meo [more.meo ...] [output.c]\n", stderr);
    status = 2;
cleanup:
    if (!meo_release_macos_snapshots(native.snapshots))
        status = 1;
    if (!driver_linux_close_source_files(&files))
        status = 1;
    if (sources)
        driver_linux_release_sources(sources, (size_t)count);
    driver_linux_release_project_sources(&project);
    free(exe_path);
    free(c_path);
    free(libraries);
    free(headers);
    free(native_sources);
    free(inputs);
    return status;
}
