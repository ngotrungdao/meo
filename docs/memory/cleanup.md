# Cleanup and exceptional exits

> **Status:** current · **Authority:** memory rules · **Owner:** ownership

Managed objects have a single owner. On a normal scope exit, return or
exception, release local owners and owned temporaries exactly once. An
embedded subtree is destroyed by its parent. A weak handle observes expiry
without extending the lifetime of the object.

## Before committing a replacement

Evaluate arguments in source order. Protect temporary values during
construction and clean them up if a later argument or allocation fails.
Recheck weak receivers before committing an operation. Failure does not
roll back side effects that already ran. Consult the individual operation
for its commit point, including [set operations](../language/collections.md#sets)
and [native output](../interop/native-resources.md).

## Exit paths

| Path | What to check |
| --- | --- |
| Return, break or continue | Clean up scopes that the control transfer leaves. |
| Typed throw | Follow [exception handling](../language/exceptions.md) and run applicable cleanup. |
| Failed construction | Release the initialized children and staged resources. |
| Cancellation | Follow [task shutdown](../concurrency/cancellation.md) before releasing storage in use. |
| Fatal failure | Keep the first failure and cleanup evidence. Do not assume a catchable exception. |

## Fatal unwinding

When a checked runtime operation fails fatally with live Meo frames, the
runtime unwinds those frames on their current stack. It releases registered
owners and enters applicable `finally` blocks from the inside out. A fatal
failure carries no catchable exception record. A finalizer can still throw
and catch an ordinary exception locally.

Fatal failure takes priority over cancellation, which takes priority over
an ordinary exception. A fatal failure during a finalizer stops that action
and continues through enclosing scopes. A saved ordinary exception is
released when superseded. A secondary exception escaping cleanup cannot
replace the fatal outcome. The cancellation budget no longer applies once
the outcome becomes fatal. During fatal unwinding the runtime emits up to
eight secondary diagnostic annotations per runtime context, then one
omission notice. Individual failing operations may still print their own
diagnostics.

A plain executable exits with failure. A scheduled fatal failure drains
the affected isolate's tasks. An awaiting parent receives `IsolateException`
if a child isolate fails. A C export keeps its context busy during cleanup,
leaves outputs uncommitted and returns `MEO_FATAL`. The failed context is
poisoned. Independent contexts remain usable.

These guarantees require intact runtime state and a live unwind boundary.
A blocked native release can delay cleanup indefinitely. Process termination,
corrupted stacks and invariant failures that call `abort()` can interrupt it.

## Regression coverage

- [Worker cleanup](../../tests/memory/ownership/ownership_audit_workers.py)
- [Channel lifetimes](../../tests/concurrency/channels/check_channels.py)

---

[Memory and ownership](README.md) · [Documentation index](../README.md)
