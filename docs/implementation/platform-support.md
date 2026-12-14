# Platform support

The current Vo4 build and executable pipeline target Windows. Python build
and test scripts prepare for portability but do not by themselves port the
compiler, runtime, native ABI, or tests.

- [Build and test commands](../../README.md#build-on-windows).
- [Planned cross-platform work](../roadmap.md#16-implementation-roadmap):
  TinyCC, compiler and tooling, filesystem, process, native interop, and
  runtime validation all require platform-specific work and verification.
- [Compiler and tooling](compiler.md) and [runtime and verification](runtime.md).
