#ifndef VO4_LLDB_WINDOWS_H
#define VO4_LLDB_WINDOWS_H

#include <wchar.h>

/* Find lldb-dap from VO4_LLDB_DAP, the compiler installation, or PATH.
   Returns an allocated wide path. */
int vo4_windows_lldb_dap_find(wchar_t **result);

#endif
