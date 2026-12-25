#ifndef VO4_CLI_COMMANDS_H
#define VO4_CLI_COMMANDS_H

#include <stddef.h>

/* Shared content for the developer entry commands. Hosts own filesystem and
   process operations; this module owns validation and template text. */
enum {
    VO4_CLI_TEMPLATE_MANIFEST = 0,
    VO4_CLI_TEMPLATE_MAIN,
    VO4_CLI_TEMPLATE_README,
    VO4_CLI_TEMPLATE_GITIGNORE,
    VO4_CLI_TEMPLATE_COUNT
};

int vo4_cli_valid_project_name(const char *name);
void vo4_cli_print_help(void);
char *vo4_cli_template_file(int kind, const char *name);
const char *vo4_cli_template_relative_path(int kind, const char *name,
                                           char *buffer, size_t capacity);

#endif
