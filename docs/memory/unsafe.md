# Unsafe boundaries and native responsibilities

> **Status:** current · **Authority:** memory rules · **Owner:** ownership

## Unsafe responsibilities

`unsafe` permits a native operation in its lexical block. Meo still checks
ownership, type compatibility, suspension and cleanup. A closure, task or
isolate declared inside that block needs its own `unsafe` block for native
calls. Ordinary calls and resource factories both require direct positional
arguments. See the [declaration tests](../../tests/interop/providers/external_declaration_cases.json).

| Boundary | Meo checks or manages | Binding author and C provider must ensure |
|---|---|---|
| C import | Supported declarations, argument types and header compatibility | Matching binary, calling convention, layout and actual behavior |
| Pointer or view | Declared type, permitted uses and tracked owner lifetime where available | Valid address, extent, alignment, mutability and lifetime. Keep call-scoped pointers within the call. |
| Owned handle | One owner, matching release contract, transfer and automatic cleanup | Return unique handles, honor success and consumption conditions, and pair acquisition with the correct release function. |
| Retained callback | Bounded delivery queue, logical close and registration storage until acknowledgement | Stop new invocations, wait for admitted invocations to return and acknowledge exactly once. Never use the context afterward. |
| C export | Explicit exports, context checks, status and result handling | Supply valid storage, check status before reading outputs and use the documented release functions for owned results. |

An `atomic_safe` declaration is a promise about native execution. It does
not permit calls outside `unsafe`. A blocked provider can delay cleanup
indefinitely. See [native blocking and shutdown](../concurrency/isolates.md#native-blocking-and-shutdown).

See [C imports](../interop/c-import.md) for declarations, [native views](../interop/native-views.md) for borrowing and [resources](../interop/native-resources.md) for transfers.

---

[Memory and ownership](README.md) · [Documentation index](../README.md)
