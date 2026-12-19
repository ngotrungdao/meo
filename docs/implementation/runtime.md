# Runtime and verification

This page contains the runtime memory and verification design. Current
implementation behavior must be checked against the runtime and tests.

## Implementation and evidence

- [Runtime fragments](../../compiler/runtime) are embedded in generated C.
- [Allocation probe](../../tests/fixtures/allocation_probe.c),
  [cleanup probes](../../tests/harness/run_probes.py), and
  [ASan runner](../../tests/harness/run_asan_tests.py) exercise failure and
  cleanup paths; they do not prove memory safety.
- Internal library-runtime groundwork groups ownership, exception, process,
  console and generated static state by runtime instance. Probes exercise
  independent instances, parallel execution, lifecycle exclusion, and fatal
  cleanup; the normal executable still uses one default instance. Experimental
  generated wrappers and headers have been exercised with separate C consumers
  on Linux, Windows, and an Android x86-64 emulator. Standalone library package
  builds are experimental and the ABI is not yet stable. A caller must prevent all future or racing use of a
  context pointer when destroying it; a busy result alone cannot make a
  destruction race or a stale pointer safe.

### Reentrant cleanup during weak invalidation

When a weak map entry expires, dropping its value can request destruction
of another subtree, for example when a stored struct owns a collection.
The [object runtime](../../compiler/runtime/object_runtime.h) uses a
per-runtime guard while weak invalidation walks the ownership links. A nested
destruction request uses the existing pending-expiration queue without
allocating, unlinking, or reclaiming the requested subtree during that walk.
After the walk finishes, cleanup drains the queued subtrees synchronously.
This is an internal ordering safeguard, not a change to the ownership rules
or a guarantee of general reentrancy. See the
[focused platform checks](platform-support.md#reentrant-weak-invalidation-cleanup).

## 14. Runtime memory and verification

- Independent logical heap/allocator state per isolate, stable addresses, no relocating compaction. Start system allocator; size-class pools, dedicated weak-block pool, large allocation bypass and bounded page caches later. Internal arenas permitted; no new user-visible arena mechanism approved in final design. Reclaim empty pages, enforce budgets, no allocation in mandatory cleanup.
- Heap class allocation first. Compiler may stack-allocate when proven safe, no new syntax; stable across suspension, weak metadata separate, invalidate before reuse, capacity checks, heap fallback for large/uncertain/deferred cases.
- Compact header target 16 bytes on 64-bit (type info pointer and weak block pointer), not finalized ABI. Compiler-generated ownership metadata via embedded fields/collection records; no universal parent/sibling pointers unless required. Partial init tracking and allocation-free destruction outrank header size.
- Built-in per-isolate memory stats, debug allocation tracking/stack traces, ownership and weak-count validation, memory poisoning, snapshots and leak assertions, allocation failure injection, randomized tests, sanitizer testing where supported, debug shutdown leak reporting. Release essential safety remains; optional expensive diagnostics.
- Distinguish live allocations, expired weak metadata, pending reclamation, native buffers/handles, coroutine stacks, channel snapshots, allocator cached/reserved pages. Quiescent leak tests account for intended survivors and pending native operations. Validate ownership tree, counts, exactly-once cleanup, no cross-isolate refs.
- Test failed allocations, partial construction, exceptions, cancellation, deep trees, self-destruction, weak expiry/reuse, channel commit races, shutdown. ASan/LSan/UBSan/TSan where supported; custom allocator hooks as needed. Tests do not constitute a proof of leak freedom.

