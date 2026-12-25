# 8.3.14.1 — Standard package dependency audit

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

**Revision 9, 2026-12-22 UTC.** Static review of the installed-source tree,
package resolver, compiler and generated runtime sources. This records
the revision 9 baseline for [the refactor checklist](../../../urgent_refactor.md).
Architecture decisions belong to 8.3.14.2.

## Observed dependencies

The five [distribution packages](../../../stdlib) have no `[dependencies]`
entries. Only console declares `native.source`. None declares native
headers or libraries. The only explicit import between shipped packages
is `std.console → std.native`, spelled `import builtin.native as native;`.
The console uses `NativeBuffer.readUtf8` to validate complete lines and
catches `native.NativeStringError` to report the byte offset. Applications
using the console need no direct native import.

| Package | Shipped Meo and native inputs | Remaining implementation dependency |
| --- | --- | --- |
| [console](../../../stdlib/console/src/console/api.meo) | Public API, error, formatting, input state, two private C declarations and [console.h](../../../stdlib/console/native/console.h) | Native error identity, core buffers and counted UTF-8 conversion |
| [filesystem](../../../stdlib/filesystem/src/filesystem/api.meo) | Three public types, five wrappers and five private declarations | Compiler-bound operations, managed strings, caller-owned buffers and lists, async file backend |
| [process](../../../stdlib/process/src/process/api.meo) | ProcessError, StreamReady, ChildProcess, pipes, argument conversion and status validation | Startup handoff and scheduler timers |
| [native](../../../stdlib/native/src/native/native.meo) | [NativeStringError](../../../stdlib/native/src/native/api.meo) since section 3 | Conversion error layout checks, decoder type and runtime implementation |
| [net](../../../stdlib/net/src/net/net.meo) | Module declaration only | Installed exception, socket types, factories and readiness backend |

`NativeBuffer`, `NativeView`, `NativeResource` and `NativeCallback` have
no module owner in the [runtime type table](../../../compiler/src/core/compiler_modules.c).
Using them alone does not establish a dependency on the `std.native`
package. Shared use of UTF-8, strings or asynchronous I/O likewise does
not establish an import. Neither `std.text` nor `std.collections` ships
today. The other packages do not import console to report errors.

## Resolution and hidden dependencies

1. [Parser imports](../../../compiler/src/frontend/parser_headers.c) route
   both spellings through `module_standard` in [compiler_modules.c](../../../compiler/src/core/compiler_modules.c).
   CLI builds resolve installed providers and share their identity. Legacy
   compiler-only imports can use [generated Meo sources and include paths](../../../scripts/embed_basic.py).
   Replacing installed C does not update that fallback's Meo declarations.
2. [package_graph.c](../../../driver/common/package_graph.c)
   resolves `std.*` and records the provider on the requesting package
   unless already present. [package_native.c](../../../driver/common/package_native.c)
   traverses declared dependencies and import edges for native ordering.
   An explicit standard import therefore already creates a resolver edge.
   Do not add relative-path dependencies solely to duplicate that edge.
3. [Manifest parsing](../../../driver/common/package_manifest.c)
   accepts one `native.source` string plus `headers` and `libraries` arrays.
   `package_load_source` reads the source inside the package root for the
   same-named module. The graph frees it. [C emission](../../../compiler/src/codegen/c/emit_c_runtime.c)
   inserts it before the managed runtime. [source_external](../../../compiler/src/core/compiler_internal.h)
   classifies externs by module, so [declaration emission](../../../compiler/src/codegen/c/emit_c.c)
   skips separate archive validation for those functions. Mixed source and
   archive declarations in one module need review before wider use.
4. [Expression parsing](../../../compiler/src/frontend/parser_expressions.c)
   requests `module_builtin("native")` by method spelling for `copyUtf8Z`
   and `writeUtf8`. [Generic scanning](../../../compiler/src/frontend/parser_generics.c)
   checks both conversion names before specialization. Section 3
   [preserves implicit uses](../../language/native-packages.md#section-3--native-interoperability)
   and shares one error emitter across receiver and pointer calls.

## Native calls and remaining bindings

### Console and native

`meoConsoleRead` and `meoConsoleWrite` are the only shipped `extern "C"`
declarations. Both are synchronous `atomic_safe` promises called inside
`unsafe` blocks. They borrow local buffers. The package C uses the C
library and Windows terminal APIs. No console-specific C emitter remains.
[Construction](../../../compiler/src/lowering/emit_c_statement_bindings.c)
still creates `MeoUtf8Decoder` with a tracked owner. The
[embedded runtime](../../../runtime/collections/embedded_runtime.h) implements
`meo_utf8_decode`, `meo_utf8_finish` and `meo_utf8_encode`.
The [network package](../../../stdlib/net/src/net/api.meo) now supplies
`NetworkError`. The native exception and `StreamReady` come from Meo.

### Filesystem

For revision 11, see the [package entry points](../../architecture/filesystem-adapters.md#package-entry-points) that replaced the first five bindings below. Revision 12 also moved [synchronous text operations](../../architecture/filesystem-adapters.md#846-synchronous-text-files) into the package.

The [provider table](../../../compiler/src/core/compiler_modules.c) and
former installer account for 16 public
signatures backed by 13 C entry points. Both read APIs have two arities.
The removal APIs share one target with different directory flags.

| Public operations | C targets | Binding |
| --- | --- | --- |
| `readAt`, `writeAt` | `meo_file_read_at`, `meo_file_write_at` | Meo wrappers over private primitives |
| `createFile`, `truncateFile`, `info` | `meo_file_create`, `meo_file_truncate`, `meo_file_info` | Meo wrappers over private primitives |
| `readText`, `readTextAsync` | `meo_file_read_text`, `meo_file_read_text_async` | Installed overloads, omitted limit becomes `INT64_MAX` |
| `writeText`, `saveText` | `meo_file_write_text`, `meo_file_save_text` | Installed functions |
| `createDirectory`, `listDirectory` | `meo_directory_create`, `meo_directory_list` | Installed functions |
| `removeFile`, `removeDirectory`, `rename` | `meo_path_remove`, `meo_path_rename` | Installed functions |

At revision 9, the compiler validated type layouts, bound selected buffer
parameters, lowered calls and embedded both synchronous and asynchronous
file operations. Revision 13 removes those dependencies. See the
[completed extraction](../../architecture/filesystem-adapters.md) for package ownership,
scoped list output, async admission and cleanup.

### Process

Revision 14 removes the primitive table and lowering for all three
argument and exit functions. The [package adapter](../../../stdlib/process/native/process.h)
uses the [startup handoff](console-process-audit.md#section-7-process-startup).
Revision 15 moves [child ownership and readiness](console-process-audit.md#child-ownership-and-readiness)
to the same package. There is no child runtime type tag or receiver lowering.

### Network and shared async runtime

[Semantic lookup](../../../compiler/src/sema/sema.c) recognizes `listen`
and `connectAsync` by module identity. [Expression checks](../../../compiler/src/lowering/emit_c_expressions.c)
restrict initializers. Receiver lowering creates owned `TcpListener` and
`TcpStream` values via `meo_tcp_new` and calls `meo_tcp_listen`, `meo_tcp_connect`,
`meo_tcp_accept`, `meo_tcp_port`, `meo_tcp_read`, `meo_tcp_write` and
`meo_tcp_close`. [TCP readiness](../../../runtime/async/readiness_runtime.h) uses
`meo_io_start`, `meo_io_wait_ready` and `meo_io_complete`.

[Program emission](../../../compiler/src/codegen/c/emit_c.c) selects file
and TCP code separately. [Isolate startup](../../../runtime/concurrency/isolate_runtime.h)
installs `meo_file_backend` and `meo_tcp_backend` explicitly. The
[shared async runtime](../../../runtime/async/async_operation_runtime.h)
already has internal registration, admission, cancellation and completion
machinery. A package interface must preserve acknowledgement before
storage release, shutdown ordering, deadlines and operation limits.

## Decisions queued for 8.3.14.2

- Separate the guarantees enforced by the language from package utilities.
  Start with the implicit native loads and exception identity. Keep
  `std.text` and the proposed extra imports conditional on actual consumers.
- Specify how a package can borrow a buffer, produce owned text, populate a
  list and report primary and close errors without privileged signatures.
  Check existing C interop before adding any new interface.
- Trace backend registration through shutdown before moving async code.
  Recheck legacy compiler-only hosts, renamed dependencies and mixed native
  inputs in 8.3.14.10–12. This audit did not run builds or leak tests.
