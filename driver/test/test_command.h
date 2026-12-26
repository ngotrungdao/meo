#ifndef MEO_TEST_COMMAND_H
#define MEO_TEST_COMMAND_H

/* Build exactly one test using the debug package profile. Caller owns the
   output basename on success. No runner executes here. */
int meo_test_debug_build(const char *selector, char **name);

#ifdef _WIN32
#include <wchar.h>
int meo_test_command_wide(int argc, wchar_t **argv);
#else
int meo_test_command(int argc, char **argv);
#endif

#endif
