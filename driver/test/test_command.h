#ifndef MEO_TEST_COMMAND_H
#define MEO_TEST_COMMAND_H

#ifdef _WIN32
#include <wchar.h>
int meo_test_command_wide(int argc, wchar_t **argv);
#else
int meo_test_command(int argc, char **argv);
#endif

#endif
