#ifndef MEO_LLDB_POSIX_H
#define MEO_LLDB_POSIX_H

/* Find lldb-dap from MEO_LLDB_DAP or PATH. Returns an allocated path. */
int meo_posix_lldb_dap_find(char **result);

#endif
