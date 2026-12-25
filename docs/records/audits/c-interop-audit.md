# 3.1 C interoperability contract audit

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

**Historical baseline.** The `forward` and `counted` probes now compile following [3.2](../../language/syntax.md#scoped-buffer-parameters) and [3.3](../../language/syntax.md#counted-utf-8-conversion). The table records the original findings.

**Decision, 2026-12-22 UTC.** Start 3.2 with a scoped Meo buffer parameter. The C call already accepts a pointer. The missing rule is how an ordinary Meo wrapper can forward the caller's buffer without acquiring a second owner. Keep ABI v2 unchanged. No new syntax, external ABI version or package privilege is approved here.

## Capability matrix

The probe names refer to the reproducible cases below. Test owners are the suites responsible for subsequent regression coverage.

| Crossing | Current evidence | Classification and compatibility decision | Test owner |
| --- | --- | --- | --- |
| Buffer forwarding | `forward` fails before its body. [Filesystem](../../../stdlib/filesystem/src/filesystem/api.meo) already forwards buffers. | Language restriction. Replace the adapter exception with scoped forwarding in 3.2. Preserve export copying. | [Package independence](../../../tests/fixtures/package_independence_tests.py) and [library clients](../../../tests/fixtures/library_package_tests.py) |
| Counted strings | `counted` fails. `decode` emits C. | A decoder can produce managed strings today. A package replacing that decoder needs a checked, independent counted conversion in 3.3. Preserve `copyUtf8Z` terminator semantics. | [Streaming](../../../tests/fixtures/utf8_streaming_tests.py) and [owned strings](../../../tests/fixtures/native_string_tests.py) |
| State and errors | `state` rejects an owning field. `decode` uses a tracked local. | Intentional ownership constraint. Keep the error identity and strong-local restriction. Move policy and evaluate ordinary result forms in 3.4–3.5. | [Borrowed strings](../../../tests/fixtures/native_borrowed_string_tests.py), streaming and package independence |
| Worker completion | `worker` rejects read-only input. `inout` emits C with the matching header. | Supported bounded staging. Multiple failure fields and readiness require a delivery contract in 3.6. Preserve existing status meanings. | [Worker cases](../../../tests/fixtures/modules/async_library/main.meo) and [operation lifetime](../../../tests/fixtures/async_operation.meo) |
| Startup and networking | `startup` and `socket` emit C using internal bindings. | Runtime integration gap. Preserve exit handoff and readiness semantics. Specify shared services in 3.6 before items 7 and 8. | [Process arguments](../../../tests/fixtures/process_arguments_tests.py) and [TCP](../../../tests/fixtures/modules/tcp_async/main.meo) |

## Call paths and lifetime contracts

### Ordinary C imports and Meo forwarding

[External parsing](../../../compiler/src/frontend/parser_external.c) distinguishes `const nativebuffer` and `nativebuffer`. [Call emission](../../../compiler/src/lowering/emit_c_construction.c) checks the local binding and reads its bytes only after argument evaluation. C gets `const void *` or `void *`. Neither carries a length. The caller owns the storage. Supply a checked count separately and restrict reads to initialized bytes and writes to the agreed range. A synchronous pointer expires on return, including an error return. A mutable call can already have written bytes on failure.

[Meo parameter parsing](../../../compiler/src/frontend/parser_declarations.c) admits `NativeBuffer` for C exports and selected filesystem adapter slots. Those wrappers pass a buffer object internally. Opening this parser branch alone would leave aliasing and escape unspecified. For 3.2 verify the final extent after evaluating later arguments, which may resize the same buffer. Reject conflicting access, resize during a live borrow, suspension and retention through fields, returns, closures or callbacks. Release the borrow on every exit. Stage output if failure must preserve the original bytes.

### Strings, state and errors

[Buffer semantics](../../../compiler/src/sema/sema_expressions.c) allow `writeUtf8`. [Receiver emission](../../../compiler/src/lowering/emit_c_builtin_receiver.c) sends encoding and decoding to the [runtime](../../../runtime/collections/embedded_runtime.h). Encoding writes only the available prefix. Decoding reads a checked offset and byte length, including embedded NUL. The local decoder keeps at most three pending bytes. Its temporary combined allocation is freed on invalid input or an empty prefix, or becomes the returned string storage. Invalid input leaves prior pending state intact. `finish` reports a truncated suffix. Keep managed allocation, strict validation and cleanup under runtime control.

A `cstring` argument is a temporary copy. A returned `cstring` is a borrowed const pointer whose validity comes from the C producer. Copy before invalidation with a readable bound including the terminator. A resource owns its handle until close or transfer. Copying a string never transfers that handle. A bounded NUL scan cannot preserve embedded NUL. Unsafe code must supply a truthful extent.

[Construction](../../../compiler/src/lowering/emit_c_statement_bindings.c) still creates the decoder owner. [Module validation](../../../compiler/src/core/compiler_modules.c) checks the [package exception](../../../stdlib/native/src/native/api.meo) layout. Intrinsic calls still construct that exception. Preserve reason, byte offset and identity for implicit, generic and legacy callers. Try scalar statuses, checked output lengths and existing C structs before adding ABI forms. A wrapper must secure cleanup before throwing and preserve a secondary close failure. Private `MeoString`, `MeoUtf8Decoder` and `MeoUtf8Result` layouts cannot serve as package contracts.

### Worker delivery and host services

The [receiver](../../../compiler/src/lowering/emit_c_builtin_receiver.c) checks unsafe context, a strong local buffer, adapter shape and any matching resource. The [worker](../../../runtime/async/async_library_runtime.h) copies the primary buffer into operation-owned writable storage. Only a successful count within the supplied length copies that prefix back. R3 permits a separate staged error buffer. Reserved adapter returns −1 through −5 and oversized counts become −4. See [status meanings](../../language/native-packages.md#scoped-worker-results). A bounded success payload can carry structured data. A package can encode operation and close details in that error buffer.

The [operation runtime](../../../runtime/async/async_operation_runtime.h) checks isolate, weak identity, range and view epoch before delivery. Timeout or cancellation revokes delivery. Keep staging and any bound handle live until final access is acknowledged. Release once even on late completion. Native code cannot retain a staging pointer beyond its work contract.

[Process wrappers](../../../stdlib/process/src/process/api.meo) use [ordinary native calls](../../../stdlib/process/native/process.h) for count, indexed argument and exit status. The host owns startup storage. The caller receives independent optional text. Preserve absent indices, typed failures and the [final return path](../../../compiler/src/codegen/c/emit_c_dispatch.c) after cleanup. No writable argument pointer crosses the package boundary.

The [TCP runtime](../../../runtime/async/readiness_runtime.h) owns socket and watch state. A listener owns its descriptor, and closing it completes pending watches. A readiness notification grants no managed buffer access. Limit transfers to the checked byte range and report partial progress. Preserve deadlines, nonblocking wakeups and shutdown acknowledgement for sockets and [child pipes](../../../stdlib/process/native/process.h). No public equivalent was established by the worker probe.

### Linking and exported ABI v2

The [package driver](../../../driver/common/package_native.c) resolves target headers and libraries. [Runtime emission](../../../compiler/src/codegen/c/emit_c_runtime.c) inserts package source or its fallback include. The standalone worker probe checks a declaration only. A successful link and replaceable implementation still require the ordinary package tests in 3.9.

[C export generation](../../../compiler/src/codegen/c/emit_c.c) copies caller bytes into a managed buffer. The C client retains its input and releases returned `meo_buffer` storage through the library. Check status before consuming output and destroy the context. Do not turn this crossing into a borrowed Meo parameter. Keep experimental forms outside the frozen baseline.

The [frozen fixtures](../../../tests/fixtures/abi_v2/exports.h) were unchanged relative to HEAD. Git tree `f2349499e6836802ac8f684117291d598296683b` covers both clients, header, Meo exports and version probe. Compare `git rev-parse HEAD:tests/fixtures/abi_v2` and `git diff HEAD -- tests/fixtures/abi_v2` before implementation. Keep new coverage separate.

## Reproduction and limits

Windows, Linux WSL and macOS gave the same eight results. In a temporary `app/main.meo` prepend `module app;` to one row at a time. Run `meoc --emit-c app/main.meo out.c`. For `inout` add `--c-header work.h` before the source. The header contains `#include <stdint.h>` followed on the next line by `int64_t work(uint8_t *, int64_t);`.

| Probe | Body after the module declaration | Observed |
| --- | --- | --- |
| forward | `void forward(NativeBuffer s_b) {} void main() {}` | Rejected, strong local required |
| counted | `void main() { NativeBuffer s_b = new NativeBuffer(2); s_b.readUtf8(0, 2); }` | Rejected, unsupported method |
| decode | `import std.native as n; void main() { NativeBuffer s_b = new NativeBuffer(2); n.Utf8Decoder s_d = new n.Utf8Decoder(); s_d.decode(s_b, 0, 2); s_d.finish(); }` | Emitted |
| state | `import std.native as n; class Box { n.Utf8Decoder s_d; } void main() {}` | Rejected, strong local required |
| worker | `extern "C" int64 work(c_in uint8 v_data, int64 v_size); void main() { NativeBuffer s_b = new NativeBuffer(1); unsafe { s_b.runAsync(work, -1); } }` | Rejected, requires `c_inout` |
| inout | Same worker with `c_inout` replacing `c_in` | Emitted |
| startup | `import std.process as p; void main() { p.setExitCode(p.argumentCount()); }` | Emitted |
| socket | `import std.net as n; void main() { n.TcpListener s_l = n.listen("127.0.0.1", 0); }` | Emitted |

Clang `-fsyntax-only` passed for both frozen clients on all three hosts. No programs were linked or executed by these probes. This audit does not establish leak freedom, old-client binary compatibility or cancellation behavior. Run those checks in 3.7 and repeat after extraction in 3.9.
