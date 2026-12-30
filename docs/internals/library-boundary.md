# Library boundaries and compiler responsibilities

> **Status:** current · **Authority:** implementation · **Owner:** compiler team

## What stays in the language

The compiler must enforce these rules even when a call goes through a
generic, an alias, a callable or a package wrapper.

* Preserve [single ownership](../memory/ownership.md). A function scope or an approved
  isolate-owned class static holds a managed root. Instance ownership is
  embedded. Weak references cannot keep a target alive. Returning a new
  owner constructs it in its destination. A native handle transfer changes
  the release obligation only.
* Preserve the [type capabilities](../language/type-capabilities.md), including value
  copying, nullability, constraints, visibility, capture, and message
  restrictions. Preserve expression order, checked conversions, smart casts,
  indexing and the [iteration protocol](../language/iteration.md).
* Preserve exception identity, unwinding and failure priority. A failed
  constructor or interrupted argument evaluation must release everything
  already acquired. Cleanup and atomic code retain suspension restrictions.
* Preserve isolate separation, task cancellation, channel message semantics
  and the [unsafe and C ABI contracts](../interop/README.md). A wrapper must
  neither authorize an unsafe call at its caller nor hide a suspension.

---

[Compiler and contributor guide](README.md) · [Documentation index](../README.md)
