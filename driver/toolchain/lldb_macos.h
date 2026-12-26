#ifndef MEO_LLDB_MACOS_H
#define MEO_LLDB_MACOS_H

/* Find lldb-dap from MEO_LLDB_DAP, the active Xcode toolchain, or PATH. */
int meo_macos_lldb_dap_find(char **result);

#endif
