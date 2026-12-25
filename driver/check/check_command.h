#ifndef MEO_CHECK_COMMAND_H
#define MEO_CHECK_COMMAND_H

#ifdef _WIN32
#include <wchar.h>
int meo_check_command_wide(int argc, wchar_t **argv);
#else
int meo_check_command(int argc, char **argv);
#endif

#endif
