# I/O and native interoperability

**Scope:** console, filesystem, process arguments and child streams, and
native C interoperability. Filesystem and process argument support also have
experimental Linux backends, as do child streams. Linux x86-64 supports native
header and static archive provider validation for emit-only source builds;
native executable linking remains Windows-specific. Broader platform and
asynchronous support remain planned.

## Design and syntax

- [Console](syntax.md#built-in-console-input),
  [process arguments](syntax.md#built-in-process-arguments),
  [child streams](syntax.md#streaming-child-processes), and
  [filesystem](syntax.md#built-in-filesystem).
- [Native interoperability design](#13-native-interoperability-ffi)
  and [initial C interop syntax](syntax.md#initial-c-interoperability-milestone).
- [Streaming UTF-8](syntax.md#streaming-utf-8),
  [owned native strings](syntax.md#owned-native-strings), and
  [native build inputs](syntax.md#native-calls-and-build-inputs).
- [Cross-platform follow-up](../roadmap.md#16-implementation-roadmap).

## Implementation and evidence

- Runtime: [console](../../compiler/runtime/console_runtime.h),
  [filesystem](../../compiler/runtime/file_runtime.h),
  [process](../../compiler/runtime/process_runtime.h), and
  [process streams](../../compiler/runtime/process_stream_runtime.h).
- Tests: [filesystem](../../tests/fixtures/filesystem_tests.py),
  [console](../../tests/fixtures/console_input_tests.py),
  [process](../../tests/fixtures/process_arguments_tests.py), and
  [native libraries](../../tests/fixtures/native_library_tests.py).
  Linux emit-only header validation has a separate
  [test harness](../../tests/harness/run_linux_native_header_tests.py).
- Native code is an explicit safety boundary: it can violate ownership
  contracts, corrupt memory, leak, or block indefinitely.

## 12. Static state, events, timers and I/O

- Static state is isolate-local and lazily initialized, with independent state. Mutable value properties and weak references may be reassigned; weak references never keep objects alive. Class static strong properties are the only global-lifetime ownership exception: syntax uses a class member such as `static Node s_root = new Node();`; it is initialized once, cannot be reassigned or transferred, and is destroyed at isolate shutdown. Static strong properties must be initialized from fresh construction, not from another owner. Top-level strong globals and static embedded roots remain prohibited. Static methods have no instance receiver and are non-virtual. Immutable compile-time constants may share. No direct cross-isolate access; channels synchronize.
- Static initialization must not suspend, switch isolates, or create an isolate. Track uninitialized/initializing/initialized/failed states and clean up partially constructed temporaries. Recursive initialization fails with a cycle diagnostic before exposing partial state; an initializer exception propagates, marks the property failed, and later access reports that failure rather than retrying. Static roots do not introduce ownership cycles: instance object properties remain weak or embedded, embedded children cannot be reparented, and weak references do not retain. All initialized static values, weak handles, and strong roots are reclaimed deterministically at isolate shutdown after tasks unwind; do not initialize new statics during cleanup. With future multiple-isolate support, storage and cleanup must be per isolate; the current single-context executable uses process shutdown.
- Events runtime-supported library, event owns subscription records, callbacks weak, auto unlink on either destruction, manual unsubscribe, registration order, synchronous default, explicit task for async, isolate-local. Dual linked lists proposed. During emission removal skips, new excluded, destruction stops, recursion independent bounded cursors; callbacks may suspend, revalidate, exception stops/propagates, cleanup all exits, no full copy. Registration high-water mark and safe cursor updates; cursor cost/exhaustion pending.
- Timers single-owner function-local strong or embedded, one-shot/repeating, monotonic clock, fixed delay default, fixed rate skips missed ticks, no overlap/unbounded queue, callbacks owning isolate may suspend. Nonowning registration, auto stop callback destruction, idempotent stop/restart, generation guards stale events, prompt removal, no dedicated thread, indexed min heap proposed. Running callback safe completion; exact cancellation/exception API pending.
- Async I/O suspends current coroutine, OS epoll/IOCP/kqueue etc and bounded blocking worker pool. Limits/backpressure for pending ops/buffers/network. Outgoing snapshot, incoming native buffer, no native pointer into managed heap across async. Revalidate destination/bounds, discard expired, no suspension final commit, cancel prevents later mutation, native buffers reclaimed only when access ends. No zero-copy V1 or suspending I/O in atomic.
- Implemented initial filesystem milestone: Windows x64 and experimental Linux support UTF-8 `readText` with an optional byte limit, create-or-replace `writeText`, staged `saveText`, bounded `readAt` and existing-file `writeAt`, exclusive `createFile`, existing-file `truncateFile`, metadata, directory creation and bounded listing, file and empty-directory removal, and rename without replacement. The module-qualified `FileError` reports the primary operation and OS code, plus any close failure. Linux no-replace rename requires `renameat2` support. See the [filesystem syntax and cleanup contract](syntax.md#built-in-filesystem). Other encodings, additional platform backends, async I/O, flushing and persistent handles remain future work.
- Initial Windows and experimental Linux child-process streaming is implemented: a strong child local starts a program with separate arguments, performs bounded `NativeBuffer` I/O for stdin, stdout, and stderr, and terminates a still-running direct child during scope cleanup. Readiness flags allow multiplexing. Windows waits for pending I/O to complete before reclamation; Linux uses nonblocking pipes without retaining pending I/O. Other backends and Windows relative executable paths are future work. See the [streaming contract](syntax.md#streaming-child-processes).
- External resources single owner, automatic runtime cleanup, idempotent explicit close, immediate logical invalidation and tracked deferred physical release, no cross-isolate/native handles exposed in safe code, no guaranteed flush on destruction.

## 13. Native interoperability (FFI)

- Planned outbound C interoperability: Vo4 library packages should be able to
  produce platform-appropriate shared libraries for use by other applications.
  Functions intended for the C interface must be explicitly marked; ordinary
  public Vo4 functions are not automatically C exports. Experimental compiler
  groundwork accepts top-level `export "C"` functions and generates C wrappers
  and a header for primitive values, but standalone library package builds are
  not yet supported and this is not a stable public ABI. Exported functions
  return a status code to C and write successful non-void results through an
  output parameter. The planned C API
  uses explicit runtime contexts with independent state, allowing different
  contexts to run in parallel; unsafe reentrant calls must be rejected.
  Additional ABI types, ownership, portable symbol isolation, package builds,
  and the complete error and concurrency contract still need work.
- Initial milestone, partially implemented: Windows bundled-TCC source-file and package builds use module-private `extern "C"` declarations and explicit `unsafe` blocks for fixed-arity, direct, positional native calls. ABI values include `int64`/`int64_t`, checked `c_int`/C `int` and `c_size_t`/C `size_t` (both represented as Vo4 `int64`), `float32`/`float`, `float64`/`double`, opaque nullable non-owning `NativePtr`/`void *`, call-scoped `cstring`/`const char *`, `nativebuffer`/`void *` and `const nativebuffer`/`const void *` parameters, and `void` returns. Zero-initialized `NativeBuffer` strong locals support checked byte access, resizing and synchronous native calls. Calls are synchronous; normal Vo4 checks and cleanup remain active. Broader native resource ownership, direct C string returns, `bool`, callbacks, variadics and other platform-specific C types are later work.
- Local native resource milestone: `NativeResource` strong locals own a handle acquired by a direct external factory and released by a specified `void (NativePtr)` external function. Explicit idempotent close and scope/error cleanup release once; `nativeresource` parameters borrow open handles synchronously. Unsafe native code must honor the unique-ownership and non-retention contracts. Broader ownership, release errors and asynchronous access remain later work.
- Owned native strings: `NativeResource.copyUtf8Z` performs an unsafe bounded UTF-8 copy to an independent Vo4 string; conversion errors are catchable as `builtin.native.NativeStringError`. The caller must guarantee the readable bound. Borrowed returned strings and direct `char *` returns remain deferred; see the [native string contract](syntax.md#owned-native-strings).
- Use repeatable `--c-header` and `--native-lib` inputs for precompiled DLLs and compatible static libraries, not user-provided C source. Packages may declare ordered `native.headers` and `native.libraries` paths. Explicit Vo4 declarations must match a supplied header and have exactly one provider among the supplied libraries; macros and static inline implementations cannot provide the external functions. `--emit-c` checks headers without linking or requiring libraries. Users deploy DLLs separately. See [initial C interoperability syntax](syntax.md#initial-c-interoperability-milestone).
- Compiling C sources included in packages is deferred; consider explicit opt-in support later, after defining toolchain, reproducibility and trust rules.
- C ABI V1, static/dynamic linking, C-compatible structs and additional platform-specific C types (c_long, c_char etc). C++ ABI and automatic header generator deferred.
- Explicit unsafe boundary for unverified native operations, safe library wrappers preferred. No direct managed class/weak/embed exposure or native pointer conversion to managed references. Strings converted, collections via buffers, structs/primitive ABI values.
- Nonblocking calls direct, blocking calls bounded worker pool, thread-affine calls appropriate thread, async completion notifications. Native workers never access managed heap directly. Async callback adapters validate registration/lifetime and enqueue to owning isolate; synchronous callbacks deferred.
- NativeBuffer and NativeResource use existing single ownership and automatic matching release; NativePtr is a nonowning unsafe address. NativeBuffer supports bounded byte access and resizing with preserved prefix and zero-initialized growth. Allocation failure preserves the old buffer until fatal cleanup. Native calls are synchronous; asynchronous access, busy exceptions and custom alignment remain future work.
- Scoped native access cannot escape/return/store/capture/suspend/cross isolates/free borrowed pointer. The earlier illustrative `borrow` syntax is NOT a requirement: use existing safe binding/runtime mechanisms first; seek approval before adding syntax or a new language mechanism.
- Async native access tracked internally, public invalidation immediate, physical reclaim only after native access ends. No second strong owner. Matching release contract includes dependencies, failure and affinity. Restricted native finalizer is not a user destructor.
- General native ownership transfer prohibited; narrowly trusted bindings may implement explicit native API transfer contract (success/failure, invalidation, final cleanup). No ordinary detach. Manual malloc/free unsafe only. Native diagnostics track registered allocations/handles/borrows/pending releases; arbitrary C internals may be untracked.
- Native code can violate contracts, corrupt memory, leak or block indefinitely. No safe forced thread kill. This remains an explicit safety boundary and unresolved reclamation limitation.

