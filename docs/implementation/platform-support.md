# Platform support

The primary Vo4 build and executable pipeline target Windows. An experimental
Linux driver is available, but does not establish full Linux support.

- Linux x86-64 on Ubuntu WSL2 has exercised source-file compilation with local
  modules, the compiler API, generated C, allocation accounting, runtime
  allocation failures, and compiler arena cleanup. The Linux filesystem backend
  supports file and directory operations, including staged saves. No-replace
  rename requires kernel and filesystem support for `renameat2`; otherwise it
  reports an error without a non-atomic fallback. Filesystem functions with
  value-only signatures can be used as callables. Process arguments, exit
  status, and child streams have been exercised on Ubuntu WSL2. Child launch
  requires `posix_spawn_file_actions_addclosefrom_np` and reports a platform
  error if unavailable. Local application package builds support scoped
  dependencies, lockfiles, `update`, `--locked`, and `--offline`. Git
  dependencies and targeted updates remain unsupported. On Linux x86-64,
  `--emit-c --c-header` validates native declarations for separate C
  compilation. Optional `--native-lib` inputs inspect indexed x86-64 ELF
  archives and require exactly one explicit provider per declaration. Shared
  library inspection, native executable linking, and package native inputs
  remain unsupported. Internal tests exercise sealed archive snapshots and
  child descriptor handoff with GCC and TinyCC; TinyCC needs binary input mode
  for descriptor paths. These tests do not establish safe provider selection
  against startup and compiler runtime symbols.
  Run the tests with an independently installed Linux TinyCC:

  ```sh
  python3 tests/harness/run_linux_cli_tests.py --tcc /path/to/linux/tcc
  python3 tests/harness/run_linux_package_tests.py --compiler /path/to/vo4c --tcc /path/to/linux/tcc
  python3 tests/harness/run_linux_core_tests.py --tcc /path/to/linux/tcc
  python3 tests/harness/run_linux_filesystem_tests.py --compiler /path/to/vo4c --tcc /path/to/linux/tcc
  python3 tests/harness/run_linux_process_tests.py --compiler /path/to/vo4c --tcc /path/to/linux/tcc
  python3 tests/harness/run_linux_native_archive_tests.py --cc /path/to/linux/tcc
  python3 tests/harness/run_linux_native_header_tests.py --compiler /path/to/vo4c --tcc /path/to/linux/tcc
  python3 tests/harness/run_linux_native_library_tests.py --compiler /path/to/vo4c --tcc /path/to/linux/tcc
  ```

  The Linux archive test exercises the portable ELF inspector and allocation
  failure cleanup independently; it does not enable native executable linking.
  The TinyCC builder requires a new, explicit output directory on Linux, so
  the Windows `tiny/` distribution need not be replaced. The Linux compiler
  build requires an explicit output outside `dist/` and `tiny/`.
- [Experimental Linux build commands](../../README.md#experimental-linux-source-builds).
- [Build and test commands](../../README.md#build-on-windows).
- [Planned cross-platform work](../roadmap.md#16-implementation-roadmap):
  TinyCC, compiler and tooling, filesystem, process, native interop, and
  runtime validation all require platform-specific work and verification.
- [Compiler and tooling](compiler.md) and [runtime and verification](runtime.md).
