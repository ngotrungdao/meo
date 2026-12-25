#ifndef MEO_LLDB_WINDOWS_H
#define MEO_LLDB_WINDOWS_H

#include <wchar.h>

/* Find lldb-dap from MEO_LLDB_DAP, the compiler installation, or PATH.
   Returns an allocated wide path. */
int meo_windows_lldb_dap_find(wchar_t **result);

#endif
