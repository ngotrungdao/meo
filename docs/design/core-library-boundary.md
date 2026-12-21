# Core language and standard library boundary

This is the 7.9.9 review and the starting point for Phase 8. All five
`builtin.*` modules remain available under their existing platform gates.
The proposed destinations below do not introduce imports or change the ABI.

## What stays in the language

The compiler must enforce these rules even when a call goes through a
generic, an alias, a callable or a package wrapper.

* Preserve [single ownership](ownership.md). A function scope or an approved
  isolate-owned class static holds a managed root. Instance ownership is
  embedded. Weak references cannot keep a target alive. Returning a new
  owner constructs it in its destination. A native handle transfer changes
  the release obligation only.
* Preserve the [type capabilities](type-capabilities.md), including value
  copying, nullability, constraints, visibility, capture, and message
  restrictions. Preserve expression order, checked conversions, smart casts,
  indexing and the [iteration protocol](iteration.md).
* Preserve exception identity, unwinding and failure priority. A failed
  constructor or interrupted argument evaluation must release everything
  already acquired. Cleanup and atomic code retain suspension restrictions.
* Preserve isolate separation, task cancellation, channel message semantics
  and the [unsafe and C ABI contracts](io-and-native.md). A wrapper must
  neither authorize an unsafe call at its caller nor hide a suspension.

## Runtime support and package candidates

Runtime support means a service needed to implement a guarantee. It does
not imply a public runtime ABI. Use the narrowest service that can preserve
the rule across success, failure and cancellation.

| Surface today | Required support | Phase 8 disposition |
| --- | --- | --- |
| `string` | Value semantics, literal and interpolation lowering, lifetime, equality, hashing, checked indexing and ABI encoding | Keep the type. Evaluate search, slicing, repetition, Unicode case operations and parse/format helpers in 8.6. Preserve nullable parse failures and checked numeric conversions. |
| Fixed arrays | Element type, extent, bounds checks, copy and native layout rules | Keep representation and checked access. Review byte and endian helpers separately. |
| `List` | Stable embedded identities, weak expiry, element cleanup and mutation checks | Evaluate convenience methods in 8.7. Keep ownership-aware construction privileged. |
| `Map` | Key equality, hashing, ordered traversal, identity keys and removal on expiry | Preserve duplicate, missing-key and replacement behavior before moving methods. |
| `Set` | Ordered membership, identity and expiry | Evaluate algebra separately. Alias-safe results cannot create another embedded owner. |
| `Channel`, `Sender`, `Receiver` | Bounded queues, rendezvous, message snapshots, cancellation and endpoint invalidation | Keep channel ownership and token rules. Never infer collection or iteration support from buffering. |
| `Task`, `Isolate` | Scheduling, stack lifetime, suspension, deadlines, completion, shutdown and static cleanup | Keep execution semantics and runtime support. Package APIs can submit work through the [async interface](async-runtime.md). |
| `NativePtr`, `NativeConstPtr` | Opaque ABI values, const and escape checks | Keep unsafe restrictions. Neither value owns the pointee. |
| `NativeResource` | Release contracts, transfer, dependency order, logical close and deferred release | Keep compiler checks and runtime accounting. Packages can own specific handles using these rules. |
| `NativeBuffer` | Bounds, exclusive access while busy and storage until acknowledgement | Keep checked storage. Extract API-specific copying and decoding where possible. |
| `NativeView` | Source identity and liveness validation | Keep the descriptor local. It cannot extend the owner's lifetime. |
| `NativeCallback` | Registration, dispatch, stop and final acknowledgement | Keep callback lifetime support. Package adapters provide provider-specific subscription logic. |
| `native.Utf8Decoder`, `NativeStringError` | Partial sequences, invalid input offsets, local state and failure cleanup | Evaluate a streaming codec in 8.6. Preserve the native conversion error type across imports. |
| `process.ChildProcess`, `StreamReady` | Unique child and pipe ownership, readiness, wait, exit and teardown | Separate from basic process functions. Move only after equivalent handle and shutdown behavior exists. |
| `net.TcpListener` | Accept cancellation and listener closure | Evaluate listen and accept adapters in 8.5. |
| `net.TcpStream` | Pending connect, bounded reads and writes, deadlines, EOF and deferred close | Move socket policy with the listener while keeping scheduler and buffer guarantees. |

## Extraction sequence and dependencies

Paths below are relative to [compiler](../../compiler/). Follow each call
from import through failure cleanup before removing its special case.

| Step | Current implementation and decision |
| --- | --- |
| 8.1 | `src/compiler_internal.h` encodes eight runtime-backed types alongside collection tags. `frontend/parser_types.c`, `sema/sema_lookup.c`, `sema/sema_expressions.c` and `sema/sema_iteration.c` under `src/` use this information. Separate type identity from capabilities first. Preserve explicit non-iterability diagnostics and generic restrictions. |
| 8.2 | `src/compiler_modules.c` resolves built-ins by distinct package identity. `src/compiler_builtins.c` installs declarations, errors, overloads and flags. Decide how standard packages are located, versioned and distributed, and how old imports resolve to the same types. A user package with the same name gets no privileges. |
| 8.3 | Move console `readLine`, `write`, `writeError` and process `argumentCount`, `argumentAt`, `setExitCode` first. Trace `emit_c_builtin.c`, `emit_c_functions.c`, `console_runtime.h` and `process_runtime.h`. Keep startup arguments, exit propagation and fatal reporting available independently. Since 8.3.8, import `print` from `std.console`. See the [behavior audit](console-process-audit.md). |
| 8.4 | Move filesystem binary offset I/O, text overloads including async reads, save, metadata, creation, truncation, listing, removal and rename. Trace `emit_c_builtin_filesystem.c`, `emit_c_callable.c`, `file_runtime.h` and `async_file_runtime.h`. Preserve `PathKind`, `FileInfo`, `FileError`, byte limits and close failures. |
| 8.5 | `builtin.net` installs `NetworkError`. TCP construction and calls also depend on semantic checks, `emit_c_statement_bindings.c`, `emit_c_builtin_receiver.c` and `tcp_runtime.h`. Keep the working implementation until adapters can acknowledge cancellation and retire storage safely. |
| 8.6 | Trace `emit_c_strings.c`, `string_runtime.h`, `numeric_parse_runtime.h` and `unicode_case_runtime.h`. Decide how to retain method spelling and Unicode version behavior without new implicit conversions. |
| 8.7 | Review `emit_c_collections.c`, `emit_c_map.c`, `map_runtime.h` and the iteration resolver per operation. Keep intrinsics where ordinary code cannot enforce element lifetime or failure atomicity. |
| 8.8–8.9 | Remove superseded recognition, effect checks, lowering and runtime inclusion together only after parity. Check `emit_c_expressions.c`, `emit_c_runtime.c`, `runtime/embedded_runtime.h` and target feature flags. Repeat the V1 matrix before retiring compatibility paths. |

The emitter files are in `src/codegen/c/` and runtime headers in `runtime/`.
Prefer Vo4 implementations with narrow platform adapters. Choosing package
names, a compatibility lifetime or new syntax requires a separate decision.

## Compatibility gates

1. Compile unchanged callers with qualified and selective imports, local
   name collisions, named arguments, overloads and supported callable forms.
   Check unsupported targets and invalid uses still reject. Start with
   [builtin_identity](../../tests/fixtures/modules/process/main.vo4).
2. Compare results, errors, suspension and cleanup against the same fixtures
   on both implementations. Include allocation failures, expired views,
   repeated close, cancellation and late completion. Verify allocations
   and native handles separately. A timeout cannot free a live provider's
   storage or guarantee that a blocked provider returns.
3. Preserve exported names, layouts, calling conventions, status codes,
   output ownership and release functions. Run the [frozen C and C++
   clients](io-and-native.md#abi-v2-compatibility-baseline) unchanged.
   Compiler tags and private runtime helpers are implementation details.
