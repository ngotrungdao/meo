#ifndef MEO_LLDB_MACOS_H
#define MEO_LLDB_MACOS_H

/* Find lldb-dap from MEO_LLDB_DAP, PATH, or the active Xcode toolchain. */
int meo_macos_lldb_dap_find(char **result);

#endif
