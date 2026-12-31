#ifndef MEO_CLI_COMMANDS_H
#define MEO_CLI_COMMANDS_H

#include <stddef.h>

/* Shared content for the developer entry commands. Hosts own filesystem and
   process operations; this module owns validation and template text. */
enum {
    MEO_CLI_TEMPLATE_MANIFEST = 0,
    MEO_CLI_TEMPLATE_MAIN,
    MEO_CLI_TEMPLATE_README,
    MEO_CLI_TEMPLATE_GITIGNORE,
    MEO_CLI_EXAMPLE_DIR, MEO_CLI_EXAMPLE_MANIFEST,
    MEO_CLI_EXAMPLE_SRC, MEO_CLI_EXAMPLE_MODULE, MEO_CLI_EXAMPLE_MAIN,
    MEO_CLI_TEST_DIR, MEO_CLI_TEST_FILE,
    MEO_CLI_TEMPLATE_COUNT
};

enum { MEO_CLI_CREATE_APPLICATION = 0, MEO_CLI_CREATE_LIBRARY = 1, MEO_CLI_CREATE_PACKAGE = 2 };
int meo_cli_create_kind(const char *name);
const char *meo_cli_create_usage(void);

int meo_cli_valid_project_name(const char *name);
typedef int (*MeoProbe)(const char *path, int search);
int meo_cli_info(int argc, const char *first, const char *second, MeoProbe probe);
int meo_cli_directory(int kind);
char *meo_cli_template_file(int kind, const char *name, int library);
const char *meo_cli_template_relative_path(int kind, const char *name,
                                           char *buffer, size_t capacity);

#endif
