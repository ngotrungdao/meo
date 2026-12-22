#ifndef VO4_STANDARD_PACKAGES_H
#define VO4_STANDARD_PACKAGES_H

#include <string.h>

/* Bump together with every installed manifest on an incompatible change. */
#define VO4_STDLIB_REVISION 30

/* The canonical leaf is the package directory, manifest name and public
   module name. IDs are internal indices, never serialized or used as paths. */
typedef enum {
    STD_FILESYSTEM, STD_NATIVE, STD_CONSOLE, STD_PROCESS, STD_NET, STD_TEXT,
    STD_PACKAGE_COUNT
} StandardPackage;

static const char *const standard_package_names[STD_PACKAGE_COUNT] = {
    [STD_FILESYSTEM] = "filesystem",
    [STD_NATIVE] = "native",
    [STD_CONSOLE] = "console",
    [STD_PROCESS] = "process",
    [STD_NET] = "net",
    [STD_TEXT] = "text",
};

/* Internal resolver result for an ordinary import that resolves to a
   catalog entry through a declared standard-library dependency. Route it
   through the qualified lookup before creating a module. */
extern const char standard_import_redirect;

/* Look up an already separated import leaf. Ordinary module lookup must
   never select a standard provider merely because the names match. */
static inline StandardPackage standard_package_named(const char *leaf) {
    for (unsigned i = 0; i < STD_PACKAGE_COUNT; ++i)
        if (!strcmp(leaf, standard_package_names[i]))
            return (StandardPackage)i;
    return STD_PACKAGE_COUNT;
}

#endif
