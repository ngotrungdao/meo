# I/O and native interoperability

> **Status:** current · **Authority:** normative language design · **Owner:** I/O and native interop

**Scope:** console, filesystem, process arguments and child streams, and
native C interoperability. Linux and macOS executables share process argument access.
Linux and macOS share the synchronous filesystem backend. Child streams also have an experimental Linux backend. Linux x86-64 supports native
header and native provider validation and executable linking. Desktop
executables support [bounded asynchronous UTF-8 reads](syntax.md#asynchronous-text-reads)
and [TCP clients and servers](syntax.md#built-in-tcp).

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
- [Cross-platform follow-up](../history/legacy-roadmap.md#16-implementation-roadmap).

## Implementation and evidence

- Runtime: [console adapter](../../stdlib/console/native/console.h),
  [filesystem](../../stdlib/filesystem/native/filesystem.h),
  [process](../../runtime/platform/process_runtime.h), and
  [process streams](../../stdlib/process/native/process.h).
- Tests: [filesystem](../../tests/fixtures/filesystem_tests.py),
  [console](../../tests/fixtures/console_input_tests.py),
  [process](../../tests/fixtures/process_arguments_tests.py), and
  [native libraries](../../tests/fixtures/native_library_tests.py).
  Linux emit-only header validation has a separate
  [test harness](../../tests/harness/run_linux_native_header_tests.py).
- Native code is an explicit safety boundary: it can violate ownership
  contracts, corrupt memory, leak, or block indefinitely.

## 12. Static state, events, timers and I/O

- Static state is isolate-local and lazily initialized. Each generic class specialization has independent static properties in each isolate, including its collection owners. Mutable value properties and weak references may be reassigned; weak references never keep objects alive. Class static strong properties are the only global-lifetime ownership exception: syntax uses a class member such as `static Node s_root = new Node();`; it is initialized once, cannot be reassigned or transferred, and is destroyed at isolate shutdown. Static strong properties must be initialized from fresh construction, not from another owner. Top-level strong globals and static embedded roots remain prohibited. Static methods have no instance receiver and are non-virtual. Immutable compile-time constants may share. No direct cross-isolate access; channels synchronize.
- Each isolate initializes a static property on first access. The initializer runs in an implicit [atomic block](concurrency.md#using-atomic-blocks). The same call restrictions apply through helpers, constructors and callable arguments. An initializer can allocate objects and read other statics. It cannot suspend, launch an isolate or call unmarked native code.
- The compiler rejects unconditional static initialization cycles, even for properties that the program never reads. It reports the chain of properties and calls. For example, the [constructor cycle](../../tests/fixtures/reject_static_cycle_constructor.meo) produces `Registry.v_marker -> Registry.s_root -> Node.constructor() -> Registry.v_marker`.
- The [analysis](../../compiler/src/effects/sema_initialization.c) follows resolved static accesses, direct calls, arguments and constructors. It checks conditions and dependencies shared by both arms of an `if`. A dependency in only one branch, a short-circuit right operand, an indirect call or a protected body with a catch can require a runtime check. The compiler also leaves loop bodies and switch arms to the runtime.
- Reading a property while its initializer is running throws `CircularInitializationException`. The read never exposes a partial value. An initializer can [catch the cycle and supply a fallback](../../tests/fixtures/static_initializer_cycle.meo). If it completes normally, subsequent reads return the completed value.
- When an exception escapes an initializer, the first caller receives that exception unchanged. Each initializer it unwinds releases partial construction, restores scheduling and marks its property failed in that isolate. Cancellation also marks the property failed and remains uncatchable. Every subsequent access to a failed property throws a fresh `InitializationException`. The runtime retains neither the original exception nor its payload. It never retries the initializer or rolls back unrelated changes. See the [single-attempt example](../../tests/fixtures/static_initializer_failure.meo).
- A `finally` block can read initialized statics. First access to an uninitialized property during cleanup produces a fatal diagnostic, including through a helper. Initialize any property needed by cleanup before entering the protected region. Each isolate unwinds tasks before releasing static roots, managed values and weak handles in reverse order of successful initialization.
- Events runtime-supported library, event owns subscription records, callbacks weak, auto unlink on either destruction, manual unsubscribe, registration order, synchronous default, explicit task for async, isolate-local. Dual linked lists proposed. During emission removal skips, new excluded, destruction stops, recursion independent bounded cursors; callbacks may suspend, revalidate, exception stops/propagates, cleanup all exits, no full copy. Registration high-water mark and safe cursor updates; cursor cost/exhaustion pending.
- Timers single-owner function-local strong or embedded, one-shot/repeating, monotonic clock, fixed delay default, fixed rate skips missed ticks, no overlap/unbounded queue, callbacks owning isolate may suspend. Nonowning registration, auto stop callback destruction, idempotent stop/restart, generation guards stale events, prompt removal, no dedicated thread, indexed min heap proposed. Running callback safe completion; exact cancellation/exception API pending.
- Async I/O suspends current coroutine, OS epoll/IOCP/kqueue etc and bounded blocking worker pool. Limits/backpressure for pending ops/buffers/network. Outgoing snapshot, incoming native buffer, no native pointer into managed heap across async. Revalidate destination/bounds, discard expired, no suspension final commit, cancel prevents later mutation, native buffers reclaimed only when access ends. No zero-copy V1 or suspending I/O in atomic.
- Implemented initial filesystem milestone: Windows x64, Linux and macOS support UTF-8 `readText` with an optional byte limit, create-or-replace `writeText`, staged `saveText`, bounded `readAt` and existing-file `writeAt`, exclusive `createFile`, existing-file `truncateFile`, metadata, directory creation and bounded listing, file and empty-directory removal, and rename without replacement. The module-qualified `FileError` reports the primary operation and OS code, plus any close failure. Exclusive rename uses `renameat2` on Linux and `renamex_np` on macOS. See the [filesystem syntax and cleanup contract](syntax.md#built-in-filesystem). Other encodings, additional platform backends, async writes, flushing and persistent handles remain future work.
- Initial Windows and experimental Linux child-process streaming is implemented: a strong child local starts a program with separate arguments, performs bounded `NativeBuffer` I/O for stdin, stdout, and stderr, and terminates a still-running direct child during scope cleanup. Readiness flags allow multiplexing. Windows waits for pending I/O to complete before reclamation; Linux uses nonblocking pipes without retaining pending I/O. Other backends and Windows relative executable paths are future work. See the [streaming contract](syntax.md#streaming-child-processes).
- External resources single owner, automatic runtime cleanup, idempotent explicit close, immediate logical invalidation and tracked deferred physical release, no cross-isolate/native handles exposed in safe code, no guaranteed flush on destruction.

## 13. Native interoperability (FFI)

### Unsafe responsibilities

`unsafe` permits a native operation in its lexical block. Meo still checks
ownership, type compatibility, suspension and cleanup. A closure, task or
isolate declared inside that block needs its own `unsafe` block for native
calls. Ordinary calls and resource factories both require direct positional
arguments. See the [declaration tests](../../tests/fixtures/external_declaration_cases.json).

| Boundary | Meo checks or manages | Binding author and C provider must ensure |
|---|---|---|
| C import | Supported declarations, argument types and header compatibility | Matching binary, calling convention, layout and actual behavior |
| Pointer or view | Declared type, permitted uses and tracked owner lifetime where available | Valid address, extent, alignment, mutability and lifetime. Keep call-scoped pointers within the call. |
| Owned handle | One owner, matching release contract, transfer and automatic cleanup | Return unique handles, honor success and consumption conditions, and pair acquisition with the correct release function. |
| Retained callback | Bounded delivery queue, logical close and registration storage until acknowledgement | Stop new invocations, wait for admitted invocations to return and acknowledge exactly once. Never use the context afterward. |
| C export | Explicit exports, context checks, status and result handling | Supply valid storage, check status before reading outputs and use the documented release functions for owned results. |

An `atomic_safe` declaration is a promise about native execution. It does
not permit calls outside `unsafe`. A blocked provider can delay cleanup
indefinitely. See [native blocking and shutdown](concurrency.md#native-blocking-and-shutdown).

### ABI v2 compatibility baseline

The [frozen package](../../tests/fixtures/abi_v2/exports.meo) and
[original header](../../tests/fixtures/abi_v2/exports.h) define the v2.0
client baseline. Keep these files fixed. Compile the
[C](../../tests/fixtures/abi_v2/client.c) and
[C++](../../tests/fixtures/abi_v2/client.cpp) clients against that header
before building the current DLL. The
[library tests](../../tests/fixtures/library_package_tests.py) exercise
the original clients across library upgrades, including context lifetime,
status codes and output preservation on failure.

The [scratch library test](../../tests/fixtures/native_scratch_tests.py)
opens and closes a native stream on successful calls and exception paths.
On Windows the [handle check](../../tests/fixtures/scratch_handles.c)
warms up the C runtime, then compares process handle counts across another
256 successful calls and 256 recovered exceptions.

Check the package version before use. The major must match and the library
minor must meet or exceed the client's required minor. Check the required
exports as well. A version alone cannot establish that a particular function
exists or that a provider follows its ownership contract. The Windows x64
checks cover this target and the exercised signatures only.

### Supported native forms

- Experimental outbound C interoperability: Meo library packages can
  produce platform-appropriate shared libraries for use by other applications.
  Functions intended for the C interface must be explicitly marked; ordinary
  public Meo functions are not automatically C exports. Experimental compiler
  support top-level `export "C"` functions and generate C wrappers
  and a header for the implemented primitive, struct and array
  forms. Standalone library builds are available
  but this is not a stable public ABI. Exported functions
  return a status code to C and write successful non-void results through an
  output parameter. Exported `bool` parameters and result pointers use C
  `_Bool`, exposed as `meo_bool` in generated headers (`bool` in C++). The
  exported ABI version is `0x00020009` for nested, map, set or nullable
  item copyback, otherwise `0x00020008` for nullable collection items,
  otherwise `0x00020007` for enums, flags, nullable primitive
  fields or managed struct elements, otherwise `0x00020006` for direct managed structs,
  otherwise `0x00020005` for map, set or additional recursive
  collection outputs, otherwise `0x00020004` for their borrowed inputs,
  otherwise `0x00020003` for nested int32 row exports,
  `0x00020002` for string array exports otherwise, and `0x00020001` for
  other libraries (major 2); ABI version
  `0x00020000` introduced the breaking change from major 1, which used
  `uint8_t` for exported `bool`. The generated API uses explicit runtime
  contexts with independent state; different contexts may run in parallel,
  while unsafe reentrant use of one context is rejected. Additional ABI types
  and general ownership conversion remain future work; the supported
  array-output ownership and release rules are specified separately.
  see the [current contract](syntax.md#c-library-exports).
- Initial milestone, partially implemented: Windows Clang-backed source-file
  and package builds, experimental Linux native builds, and experimental Apple
  Silicon macOS native build paths use module-private `extern "C"` declarations
  and explicit `unsafe` blocks for fixed-arity, direct, positional native calls.
  Non-null fixed-width integer parameters and results map to matching C
  `intN_t`/`uintN_t`; `bool` maps to C `_Bool`; `float32`/`float64` map to
  `float`/`double`; non-null `char4` maps to C `uint32_t`, not `char` or
  `wchar_t`. Imported external parameters also support call-scoped `c_in` and
  `c_inout` pointers to fixed-width signed/unsigned integers, `float32`,
  `float64`, `char4`, `bool`, and all 17 C integer aliases below. `c_in` uses a const pointee and `c_inout` a
  mutable pointee; the supplied header must match the exact C type and
  qualification. Fixed-width integer, float, and `char4` borrows pass the actual
  local address; bool and C aliases use exact-C-type staged storage with checked
  conversion and post-call mutable copyback. Repeated same-type borrows preserve
  alias identity; incompatible pointee types for one local are rejected.
  Calls require `unsafe`; native code must not free or retain the pointer,
  or access it after the synchronous call. For these scoped borrows, the only
  permitted borrowed-pointer return is the immediate-copy `c_borrow` result,
  not an escaping pointer. The separate `c_ptr T` declaration supports only
  the opaque non-owning pointer results described below. Mutable `char4` values are checked
  after the call, with application fatal cleanup or exported-library
  `MEO_FATAL` and context poisoning. A C-provided
  `char4` result is checked as a Unicode scalar after the native call. In an
  application this triggers the existing fatal runtime cleanup; inside an
  exported-library call it returns `MEO_FATAL` and poisons the context.
  Exported-library C arguments with invalid `char4` scalars are rejected with
  `MEO_INVALID_ARGUMENT` before Meo is entered, preserving outputs and error
  state and leaving the context reusable. Imported `c_borrow T` and
  `const c_borrow T` results copy C `T *` and `const T *` into nullable Meo
  scalars, including checked `int64?`/`uint64?` for the C aliases. Null
  remains distinct from zero. The non-null pointee must be valid, aligned and
  readable through the immediate copy, before borrow copyback and temporary
  cleanup; no pointer escapes and no ownership transfers. Direct nullable
  primitive argument and result declarations remain out of scope. Other
  optionality conventions require an API-specific wrapper/conversion.
  There is no universal nullable-scalar mapping or
  generated option struct. Nullable `NativePtr` still maps to nullable C
  `void *`, and existing non-null scalar `c_in`/`c_inout` borrows remain
  supported. Other ABI
  values include the C integer aliases `c_char`, `c_signed_char`,
  `c_unsigned_char`, `c_short`, `c_unsigned_short`, `c_int`,
  `c_unsigned_int`, `c_long`, `c_unsigned_long`, `c_long_long`,
  `c_unsigned_long_long`, `c_size_t`, `c_ptrdiff_t`, `c_intptr_t`,
  `c_uintptr_t`, `c_intmax_t`, and `c_uintmax_t`. These 17 aliases retain
  their exact target C types in external function parameters and results,
  scoped pointer parameters, and C struct fields, and use
  checked Meo `int64` or `uint64` values as specified in the
  [syntax contract](syntax.md#initial-c-interoperability-milestone). None of
  the aliases is an ordinary Meo value type or a C library export type. The
  declaration and supplied-header checks use the exact target C types, not
  just matching sizes. A target type whose range exceeds mapped Meo `int64`
  or `uint64` is explicitly unsupported; width-guard tests simulate such
  paths but are not tests on real wider targets. Also supported are
  opaque nullable non-owning `NativePtr`/`void *` and
  `NativeConstPtr`/`const void *`,
  call-scoped `cstring`/`const char *`, `nativebuffer`/`void *` and
  `const nativebuffer`/`const void *` parameters, borrowed `cstring`/
  `const char *` returns represented as nullable `NativeConstPtr`, and `void` returns.
  Zero-initialized `NativeBuffer` strong locals support checked byte access,
  resizing and synchronous native calls. Calls are synchronous; normal Meo
  checks and cleanup remain active. In standalone-library exports, fixed-width
  integers use corresponding C types, floats use `float`/`double`, exported
  `bool` uses C `_Bool` through header type `meo_bool`, and non-null `char4`
  uses `uint32_t`. This is ABI major 2; old major-1 headers and libraries must
  not be mixed with the new ABI. Imported external `bool` remains C `_Bool`,
  independently of this export ABI revision.
  C callers supplying an invalid `char4` scalar receive `MEO_INVALID_ARGUMENT`
  before Meo is entered. Nullable `char4` remains unsupported at this boundary.
  Other native ownership forms, general owned `char *` conversion, callbacks,
  variadics and additional platform-specific C types not listed in the
  implemented scalar mappings remain later work.
- Local native resource milestone: `NativeResource` strong locals own a unique handle acquired by a direct external `NativePtr` or typed `c_owned T` factory, and released by a matching external `void` function or supported status-release binding. Typed scalar and complete/incomplete native-struct pointees are supported; `c_in`/`c_inout` resource borrows must match the exact pointee and constness. Explicit idempotent close and scope/error cleanup release once; `nativeresource` parameters borrow open `void *` handles synchronously. Unsafe native code must honor unique-ownership, non-retention and release contracts. `c_owned_out T` separately acquires outputs into matching initially closed owners, registers NULL or unique handles regardless of the native status result, and cleans them up on scope exit and failure. Transfer parameters support independent binding-declared boolean, integer (including exact literal equality/inequality), pointer-nullness, or unconditional policies for multiple owners; this remains a narrow `NativeResource` mechanism, not general ownership transfer. See the [owned resource](syntax.md#owned-native-strings), [owned output](syntax.md#owned-native-output-slots), and [conditional transfer](syntax.md#conditional-native-ownership-transfer-pilot) contracts.
- Native strings: `NativeResource.copyUtf8Z`, `NativePtr.copyUtf8Z`, and `NativeConstPtr.copyUtf8Z` perform bounded UTF-8 copies only inside `unsafe`, yielding independent Meo strings; conversion errors are catchable as `builtin.native.NativeStringError`. A `cstring` result or C struct field is a nullable `NativeConstPtr` borrowing exactly C `const char *`, not an automatic copy or owned return, and cannot feed mutable `void *`. For a field, reads and writes only access the borrowed pointer; the user must guarantee the pointer's lifetime, constness, and readable bound. Copy with `copyUtf8Z` inside `unsafe` using the actual readable extent. `cstring` parameters still copy for the call. See [owned](syntax.md#owned-native-strings) and [borrowed](syntax.md#borrowed-native-strings) contracts.
- Scoped native structs: `extern "C" struct` defines a limited header-backed value. [Explicit C names](syntax.md#explicit-c-binding-names) allow a local name for a C tag, a typedef or a C function without changing its ownership contract. Imported external functions can pass and return it by value; `c_in`/`c_inout` borrow matching locals for synchronous calls. Fields support the 17 C integer aliases above, fixed-width integers, `bool`/C `_Bool`, `float32`/`float64` with C `float`/`double`, non-null `char4`/C `uint32_t`, `NativePtr`/C `void *`, `NativeConstPtr`/C `const void *`, borrowed `cstring`/C `const char *` exposed as `NativeConstPtr`, and already-defined native C structs embedded by value. The actual header-defined storage is used and field types, offsets, size, and alignment are checked; repeated borrows preserve identity. Pointer fields are nullable but non-owning; class fields still reject native pointers. Invalid returned or mutably borrowed `char4` fields, including nested fields, cause application fatal cleanup or library `MEO_FATAL` and context poisoning. Nullable value fields remain unsupported. Separate [library exports](syntax.md#c-library-exports) support a limited set of unmanaged export records by value. See the [import contract and limits](syntax.md#scoped-pointers-to-c-structs).
- Scalar borrows: imported external parameters support non-null and nullable `c_in`/`c_inout` for fixed-width signed/unsigned integers, `float32`, `float64`, `char4`, `bool`, and all 17 C integer aliases, with exact C pointee and const types. Nullable absence passes `NULL`; present nullable locals use call-scoped staging, and mutable copyback never changes presence. Nullable parameters also accept matching non-null locals, without allowing the reverse. Bool uses staged C `_Bool`, not `uint8_t`; aliases stage exact C types with checked conversion. Repeated same-type borrows of one local share an address, including mixed nullable and non-null parameters. Non-null fixed-width integer, float, and `char4` storage remains borrowed directly; nullable values, bool, and aliases are staged. This does not add scalar borrows to the C library export ABI. The same scalar set supports [immediate-copy `c_borrow` results](syntax.md#borrowed-scalar-results). See the [scalar pointer contract](syntax.md#scoped-pointers-to-scalar-values).
- Use repeatable `--c-header` and `--native-lib` inputs for precompiled DLLs and compatible static libraries, not user-provided C source. Packages may declare ordered `native.headers` and `native.libraries` paths. Explicit Meo declarations must match a supplied header and have exactly one provider among the supplied libraries; macros and static inline implementations cannot provide the external functions. `--emit-c` checks headers without linking or requiring libraries. Users deploy DLLs separately. See [initial C interoperability syntax](syntax.md#initial-c-interoperability-milestone).
- Experimental macOS arm64 source, package and library builds accept compatible dylibs with deferred binding and [checked static archives](native-packages.md#static-archives-on-macos-arm64). See the [macOS Clang backend status](../records/platform/macos-backend-and-linker.md#experimental-macos-clang-backend).
- Packages support inline `source` or ordered `sources` and [independent C units](native-packages.md#independent-c-units-and-embedded-providers). Source-only packages can share validation headers. [Mixed providers](native-packages.md#r1-mixed-native-providers) identify their linked symbols. These explicit package inputs do not enable build scripts.
- A complete or stable C ABI remains future work; supported scalar mappings do not complete C interop. Broader C-compatible structs and C types not listed in the implemented scalar mappings remain future work. C++ ABI is deferred.
- Explicit unsafe boundary for unverified native operations, safe library wrappers preferred. No direct managed class/weak/embed exposure or native pointer conversion to managed references. Strings converted, collections via buffers, structs/primitive ABI values.
- Nonblocking calls direct, blocking calls bounded worker pool, thread-affine calls appropriate thread, async completion notifications. Native workers never access managed heap directly. Async callback adapters validate registration and lifetime before enqueueing to the owning isolate. Only [call-scoped scalar replies](#synchronous-callback-feasibility) permit a synchronous application decision.
- NativeBuffer and NativeResource use existing single ownership and automatic matching release; NativePtr is a non-owning unsafe address value, not a strong managed object. NativeBuffer supports bounded byte access and resizing with preserved prefix and zero-initialized growth. Allocation failure preserves the old buffer until fatal cleanup. `NativePtr`/`NativeConstPtr.copyToBuffer` and mutable `NativePtr.copyFromBuffer` provide unsafe bounded copies with fatal range/null failures; they do not prove native memory validity. Native calls are synchronous. Internal asynchronous operations follow the [resource lifetime rules](ownership.md#outstanding-asynchronous-operations). The public asynchronous interface remains in 7.8.
- [Read-only string arrays](syntax.md#read-only-string-arrays) use temporary
  `const char *const *` vectors for `c_in cstring[]` or typed UTF-8 views for
  `c_in string[]` and deeper dimensions. C borrows the copies only for the
  call; the outer count remains explicit.
- Typed array parameters and header-backed struct arrays borrow strong list
  storage for the call; only `uint8[]` also accepts `NativeBuffer`. Fixed-width
  scalar and native-struct lists use typed storage; bool and all 17 C integer
  alias arrays use staged exact-C-type storage with checked conversion and
  mutable copyback. Optional `[]?` parameters distinguish NULL from a
  present-empty list/buffer, whose pointer is guaranteed non-NULL. Compatible
  repeated borrows of the same list preserve pointer identity. Native code
  must honor counts, bounds, constness, list mutation, pointer lifetime and
  non-retention obligations. Explicit `c_ptr T` and `const c_ptr T` provide
  opaque non-owning typed pointer results and pointer slots: `c_in` makes the
  outer pointer-to-pointer slot read-only (`T *const *`), while `c_inout`
  allows replacement (`T **`); `const c_ptr T` independently qualifies the
  pointee. A nullable slot parameter permits NULL at the outer level, distinct
  from a `NativePtr` local whose inner pointer value is NULL. Incomplete
  `extern "C" struct Tag;` declarations are pointer-only. Type erasure does
  not verify actual pointee, bounds, provenance or lifetime. `c_owned_out T`
  registers every NULL/unique typed output on every return regardless of
  status, but only into matching initially closed `NativeResource` locals.
  General ownership transfer and detach are not supported; only the narrow
  explicit transfer contracts described in the
  [implemented contract](syntax.md#conditional-native-ownership-transfer-pilot)
  cover those `NativeResource` cases. Callbacks and concurrency are
  not supported.
- Scoped native access cannot escape/store/capture/suspend/cross isolates/free borrowed pointer. The narrow `c_borrow` immediate-copy return exception does not permit pointer escape. The earlier illustrative `borrow` syntax is NOT a requirement: use existing safe binding/runtime mechanisms first; seek approval before adding syntax or a new language mechanism.
- Async native access tracked internally, public invalidation immediate, physical reclaim only after native access ends. No second strong owner. Matching release contract includes dependencies, failure and affinity. Restricted native finalizer is not a user destructor.
- General native ownership transfer and detach remain unsupported. Implemented forms are `c_owned_out T` every-return registration, the conditional owned-output predicates, and the explicit transfer policies in the linked contract. Each binding declares its own ownership semantics; no generic success convention is inferred. Other C signatures require an API-specific adapter; broader transfer cases remain an open design question. Manual malloc/free unsafe only. Native diagnostics track registered allocations/handles/pending releases; arbitrary C internals may be untracked.
- Conditional owned outputs are implemented with per-output raw-result
  predicates (`true`/`false`, zero/nonzero, NULL/non-NULL, and exact integer
  equality/inequality). On a matching result C must supply NULL or a unique
  owned handle; otherwise Meo does not read or validate the slot and C retains
  or releases anything it wrote. Existing `c_owned_out` remains unconditional.
  Matching outputs are registered before fallible post-call work. See the
  [owned-output contract](syntax.md#owned-native-output-slots).
  Explicit local-to-local moves, typed internal top-level resource returns,
  and owning instance fields are supported by a narrow `NativeResource`-only
  pilot. Each [explicit transfer](syntax.md#explicit-resource-transfers)
  requires an `unsafe` block. A committed move closes the source and
  preserves the matching release.
  This does not expose resource handles through the C ABI.
  The implemented status-release slice is limited to a `c_int` result with
  `c_release_if_nonzero`. Its one non-nullable release parameter is either
  `NativePtr` or a typed `c_in`/`c_inout T` pointer matching the owner's exact
  pointee and constness. Other status result types and release predicates
  remain planned.

  **Binding contract:** the native release must consume the handle on every
  return, including nonzero status. Meo disarms the owner before calling C.
  Explicit `close()` returns the raw status as `int64?`; `null` means no
  release call was made because the owner was already closed, including after
  transfer. Explicit close reports no diagnostic: the caller handles the
  returned status. During automatic cleanup, zero emits no diagnostic and
  each nonzero result prints a fixed failure line to stderr. Cleanup continues
  releasing other owners and does not replace a primary exception, fatal
  outcome, or library-call result. This diagnostic is stderr-only and best
  effort, not a structured library channel. Cleanup and status handling do not
  allocate or introduce a fallible conversion. This remains an unsafe contract
  that native code can violate; exact syntax and validation for other forms
  remain future work. See
  [status-returning releases](syntax.md#status-returning-releases).
  Bounded strong-local byte views are implemented as
  `new NativeView(owner, offset, count)`, with Meo-known buffer bounds or an
  explicit unsafe native-resource extent/lifetime contract. Const resources
  yield read-only views. Weak backing identity plus non-wrapping structural
  epochs reject access before touching storage after a size-changing resize,
  close, consumed transfer, reacquisition or destruction. Unchanged-size
  resize and unconsumed conditional transfer preserve validity. Invalid
  accesses use fatal cleanup, not exceptions. See the
  [view contract](syntax.md#bounded-native-views) and
  [focused fixtures](../../tests/fixtures/native_view_tests.py).
  Supported resource owner moves retain the backing object and preserve views;
  broader ownership and status-returning releases remain incomplete.
  Arbitrary native pointers remain
  unsafe; callbacks/concurrency/isolation are not implemented by this
  milestone.
- Native code can violate contracts, corrupt memory, leak or block indefinitely. No safe forced thread kill. This remains an explicit safety boundary and unresolved reclamation limitation.

### C ABI expansion: design and validation plan

The scalar subset, limited unmanaged struct exports by value and
copy-in/copy-in-out `c_in`/`c_inout` pointers, imported struct values, scoped
struct pointers, typed primitive/struct array parameters, owned typed
`c_array_out` results, immutable `List<string>` input/output arrays, and the
borrowed-input/owned-output `List<embed List<int32>>` slice, plus recursive
borrowed `c_array` inputs and owned `c_array_out` outputs with supported value leaves, are
implemented as experimental ABI slices, not a stable or complete ABI. The
[syntax contract](syntax.md#c-library-exports) describes their exact
representations and limits. Direct managed structs use borrowed input views
and distinct owned result descriptors with one typed release per root.
String fields carry UTF-8 byte lengths. Owned collection fields include an
explicit presence flag, preserving absent versus present-empty values.
These views also work as collection items, including hashable keys. Enum
backing integers and flag masks are validated. Nullable primitive fields
store presence and payload inline. Nullable collection items use the same
presence convention for supported values, including string and struct
views. Null keys and set elements participate in duplicate checks.
Weak targets and class instances never cross as raw pointers.
Fixed-shape mutable collections with unmanaged value leaves use disjoint
caller buffers. Validate all ranges before invocation and stage all writes
before publication. Preserve map keys and order; sets may change members
without changing size. Remaining work
includes direct collection returns and managed struct or string-array
copyback; additional declaration forms and
their interactions with ordinary Meo values require specification and tests.

**Recursive collection outputs.** Borrowed inputs
are deep-copied, with duplicate map keys and set elements rejected before
the exported body runs. Outputs are measured and validated before packing
the whole tree into one aligned allocation per nonempty root. The wrapper
tracks each staged block until all outputs succeed. Only then does it publish
descriptors and register tokens for typed release with the same live context.
Overlapping writable slots and nonzero output descriptors are rejected.

Meo supports [nested collections](collections.md#nested-collection-ownership)
such as `List<embed List<int32>>` and `Map<string, embed Set<int32>>`.
Both accept borrowed C input and support owned output.
Embedded input children are always present, even when empty.
Ordinary weak-list
entries also reject null and automatically disappear when their target dies,
so they cannot directly represent a nullable inner slot or own an output
subtree.
If nullable nested slots are introduced, their search and removal semantics
must agree, without changing ordinary weak or embedded lists, and construction
and recursive destruction need allocation-failure, overflow, and lifetime tests.

**Target scalars and enums.** The implemented scalar subset maps Meo fixed-width
signed and unsigned integer types to the matching C `intN_t`/`uintN_t` types,
external `bool` to the target C compiler's `_Bool` type, `float32` and
`float64` to `float` and `double`, and non-null `char4` parameters/results to
C `uint32_t` carrying a Unicode scalar. This `char4` mapping is implemented
for external declarations, standalone-library exports, and non-null C struct
fields. Supplied-header validation checks declared types, not only
size. Standalone library exports use the fixed-width integer and floating-point
types, and exported `bool` uses `_Bool` for both parameters and output pointers.
The generated header exposes `meo_bool` as `_Bool` in C and `bool` in C++; its
generated implementation signatures use `_Bool`. ABI version `0x00020000`
(major 2) intentionally breaks compatibility with the earlier `uint8_t` bool
representation. Generated headers reject mixed major-1 and major-2 headers,
and dynamic callers must check the runtime ABI version. Imported external
`bool` continues to use C `_Bool`; that mapping is separate from the export ABI
revision. See the syntax guide for `char4` scalar validation and failure
behavior. Focused `char4` checks have been run on Windows, WSL Linux x86-64,
and Apple Silicon macOS. Focused exported-`bool` ABI-v2 checks also passed on
all three platforms; Windows and Linux used the generic library-package
fixture, while macOS used its platform-specific package harness because the
generic fixture expects an ELF `.so`. The C++ header signature was
syntax-checked, not run. These checks are not full C ABI certification.
Direct nullable-scalar boundaries are intentionally out of scope rather than
a pending universal mapping: C optionality is API-specific and requires an
API-specific wrapper/conversion. Nullable `NativePtr` and existing non-null
scalar borrows remain supported. Nullable value-type struct fields, export arrays, callbacks,
broader struct exports, and broader ownership remain unsupported or open
as described above; see the exact
[platform verification scope](../records/platform/native-runtime-and-abi.md#exported-bool-abi-v2).

The 17 implemented C integer aliases and their checked Meo source/result
ranges are listed in the [syntax contract](syntax.md#initial-c-interoperability-milestone).
Plain C `char` has target-dependent signedness and limits and represents a C
byte, not the Unicode scalar `char4`; it was signed on the tested targets.
C `long` is 32 bits on tested Windows x86-64 and 64 bits on tested Linux
x86-64 and Apple Silicon macOS. `c_size_t` uses Meo `uint64` and preserves
`SIZE_MAX` on the tested 64-bit targets. The wider-result check uses
`unsigned __int128` to simulate a result above `UINT64_MAX`; no actual
wider-`size_t` target was tested. No 32-bit or greater-than-64-bit target is
claimed. Wider target types are unsupported; width-guard tests simulate some
paths, not a real wider target, and the syntax contract notes guard gaps.
Define and validate any further aliases before adding them.

C enum functions can practically use `c_int` or `c_unsigned_int` when the
target C enum is compatible with that integer type and the compiler accepts
the actual header signature. A Meo enum backing type does not establish that
compatibility. Align member values manually and explicitly convert the
integer result to the Meo enum; `fromInt64` rejects unknown values and
`tryFromInt64` returns null. There is no automatic C enum mapping or
member-name validation. See the [syntax and conversion details](syntax.md#c-enum-calls-through-integer-aliases)
and [focused platform evidence](../records/platform/native-runtime-and-abi.md#c-enum-integer-alias-probe).
Other representations and broader ABI coverage remain incomplete.

**Pointers and structures.** Implemented call-scoped pointer borrows cover
header-backed C structs and the scalar types listed in the
[syntax contract](syntax.md#scoped-pointers-to-scalar-values). Scalar `c_in`
and `c_inout` parameters pass a read-only or mutable pointer; repeated same-type
borrows preserve identity. Fixed-width signed/unsigned integers, `float32`,
`float64`, and `char4` use the actual matching local address. Bool and all 17
C aliases use staged exact-C-type storage with checked conversion and mutable
copyback; aliases require the table's `int64`/`uint64` local mapping.
Nullable scalar `c_in`/`c_inout` parameters and typed array views over strong
lists (or `NativeBuffer` for `uint8[]`) are implemented. Nullable `null` passes
`NULL`, nullable locals pass either `NULL` or a call-scoped staged pointer, and
`c_inout` copies back only to a local that was present. Repeated borrows of one
nullable local with the same native pointee type share the staged address.
Matching non-null locals can also be passed to nullable parameters and retain
identity with non-null borrows of the same native type. Typed array parameters
support scalar/alias and native-struct elements and read-only string lists as described in the
[syntax contract](syntax.md#typed-byte-array-pointers); lengths are separate
parameters. Fixed-width scalar and native-struct arrays use typed storage;
bool and C integer aliases use staged exact-C-type storage with checked
conversion and copyback. Empty lists supply a non-NULL pointer; nullable `null`
supplies NULL. Compatible repeated borrows of a list preserve identity.
Mutable `char4[]` elements and mutable native-struct `char4` fields are
validated after the call.

The separate `c_ptr T` forms support declared typed-pointer results and
pointer-to-pointer arguments with explicit outer-slot and inner-pointee
constness. `extern "C" struct Tag;` supports opaque incomplete tags as
pointer-only types; pointer-slot constness matches the C header and a nullable
slot parameter may pass NULL at the outer level. These forms do not validate
the actual address, pointee, bounds, provenance, or lifetime. A compatible
borrowed argument or temporary may still be returned through `c_borrow` only
for the [immediate scalar copy](syntax.md#borrowed-scalar-results); it may not
escape as a `c_ptr` result. Native code must not retain or free call-scoped
borrows or use them after the call, and must honor bounds and constness.
Long-lived opaque pointer values can be held in or returned from functions as
`NativePtr`/`NativeConstPtr`, but remain caller-managed, non-owning addresses;
the compiler does not establish that the pointee remains alive. Arbitrary
dereferencing, pointer arithmetic, and general ownership transfer remain
unsupported and require separate lifetime and ownership design.
Header-backed C structs also support inherently nullable, non-owning
`NativePtr`/C `void *` and `NativeConstPtr`/C `const void *` fields.
Class fields still reject these types. The user owns
pointee lifetimes and release; Meo does not dereference or free these fields.
Native mutation through a pointer field remains unsafe, including through a
shallow `c_in` struct borrow. See the [C struct contract](syntax.md#scoped-pointers-to-c-structs).
For returned native strings, specify borrowed versus owned storage, nullability,
length or terminator bounds, encoding, and the matching release operation
explicitly. Borrowed strings are copied while their native storage is known to
remain valid; owned strings must be released exactly once on success and all
error paths. Native memory is never implicitly freed with an unrelated allocator.

A class has no C ABI layout. A header-backed `extern "C" struct`
declaration must describe supported fields and their C types, declaration
order, nesting, target alignment, size and padding, and must be checked against
the supplied C header for the target compiler. Field representation and offsets
must agree, not just total size. Do not assume that separately declared C
struct types can be freely aliased; use an ABI-correct representation and
conversion strategy. Managed references, nullable Meo representations, packed
fields, bitfields, unions, flexible arrays, and compiler-specific attributes
are not automatically C-compatible. Imported struct-by-value arguments and
results are implemented for the limited header-backed fields in the syntax
contract. Declare a Meo-defined export layout with `record`, or
`public record` for cross-module use. An unmanaged record can cross by value, through
copy-in `c_in` or through copy-in-out `c_inout`. Its fields can hold
fixed-width numbers, `bool`, `char4`, their supported nullable forms,
enums, flags and recursively supported export records. Supported managed
fields such as strings and embedded collections use generated views and
the corresponding result release functions. See the
[export contract](syntax.md#c-library-exports).
Further combinations require
calling-convention tests on each target and backend, including both directions.
Reject unsupported combinations rather than emitting guessed layouts.
The [historical Linux x86-64 probe](../records/platform/linux-and-android.md#linux-x86-64-c-struct-abi-probe)
found a TinyCC/GCC mismatch for one mixed struct passed by value. Validate
additional Clang targets and layouts separately; focused tests are not ABI
certification.

Equal size, alignment, and mapped field offsets cannot prove that two C struct
definitions are compatible: a header can contain an additional member in what
the other declaration treats as padding. The implemented subset uses the
supplied header's actual struct definition in generated C, stores that actual
struct, and passes the local's address directly. This preserves aliasing
without staging or copy-back. Field type, offset, size, and alignment checks
do not prove that the header contains no omitted members; the binding author
must supply a complete, supported declaration and honor the native lifetime
contract. The implemented `c_int` conversion rejects out-of-range values
before writing native-width storage; fixed-width fields use their matching
Meo and C types. Any future field conversion must likewise reject
out-of-range values.

The implemented scoped pointer binding uses this syntax:

```meo
// C header: struct CPoint { int x; };
extern "C" struct CPoint {
    c_int v_x as "x";
}
extern "C" void read_point(c_in CPoint v_point);
extern "C" void move_point(c_inout CPoint v_point);
```

`as "x"` names the corresponding C field; `c_in` is a read-only pointer and
`c_inout` is a mutable pointer for the duration of the call. Arguments must be
matching non-null locals; multiple borrows of one local alias. Nullable
struct borrows, out-only behavior, and other pointer field
types remain future work. The currently supported field types and exact header checks are
specified in [syntax](syntax.md#scoped-pointers-to-c-structs).

For an API that cannot use the implemented struct-value subset, a binding
author may be able to provide a precompiled C bridge that exposes supported
scoped pointers to Meo. For example:

```c
/* The native API declares struct CMeasure and measure_by_value. */
void measure_bridge(const struct CMeasure *input, struct CMeasure *output) {
    *output = measure_by_value(*input);
}
```

Declare `measure_bridge` in the supplied header and bind it with `c_in` and
`c_inout`:

```meo
// C header: struct CMeasure { int64_t serial; double fraction; };
extern "C" struct CMeasure {
    int64 v_serial as "serial";
    float64 v_fraction as "fraction";
}
extern "C" void measure_bridge(c_in CMeasure v_input, c_inout CMeasure v_output);
```

Compile the bridge with a compiler and settings compatible with the native
library's ABI, and distribute the resulting native library for each target.
The bridge must honor the scoped-pointer contract and the called API's
ownership rules. This does not extend the supported Meo field types or fix
incompatible native object formats; the Meo backend must still be able to link
the bridge. The Linux x86-64 regression tests exercise a GCC-built bridge and
provider with a Clang-built Meo caller, including aliased input and output.

**Callback design.** A Meo callable is not a C function pointer. Initial
support requires an explicit signature and an adapter conforming to the target
C ABI. The callback's registration owns or otherwise tracks its adapter and
state until native unregistration has completed and all in-flight calls have
finished; failed registration and partial construction must release everything
exactly once. The native API must provide a contract that makes unregistration
and callback quiescence possible. Never free callback state while native code
can still call it, and do not assume C prevents calls after unregistration.

Keep separate synchronous and retained-callback contracts when extending
either. Synchronous callbacks must specify reentrancy and the enclosing
context; retained callbacks must specify foreign threads, dispatch to the
owning context or isolate, shutdown, and a non-deadlocking unregistration
protocol. No Meo exception or runtime unwind may cross C frames: adapters need
an explicit error result/reporting contract appropriate to the C signature.
Arbitrary C code can violate these contracts, so callback use requires an
unsafe boundary. General callback signatures, thread attachment, error
mapping and APIs without a user-data pointer remain open design decisions.

**Retained callbacks:** the [public binding](syntax.md#retained-native-callbacks)
accepts `int64` notifications. The [runtime adapter](../architecture/runtime.md#retained-callback-pilot)
copies the value or reports rejection; it never calls Meo on the producer's thread.
Registration failure must leave no retained pointer or in-flight call.
Successful registration requires a nonblocking stop request and exactly one
acknowledgment after all admitted calls return and further calls are impossible.
Providers unable to guarantee this lifetime are outside the pilot contract.

### Synchronous callback feasibility

Phase 16.6A extends the [scalar reply form](syntax.md#synchronous-scalar-replies)
to independently selected input and output types. The original
[SQLite example](../records/phase-16/synchronous-replies.md) needs three
application decisions before `sqlite3_step` can return its first row.
The [cursor alternative](../guides/native-review.md#choose-where-a-callback-gets-its-answer)
still works when a decision can wait until a row arrives.

For input `I` and output `O`, the provider takes the seed by value, a
callback of type `int (*)(uint64_t, I, O *)` and a `uint64_t` ticket,
then returns `O`. The compiler supplies the callback and ticket. For
example, the C side of `c_reply<int64, bool>` is

```c
typedef int (*Predicate)(uint64_t ticket, int64_t input, _Bool *out);
_Bool scalar_accept(int64_t seed, Predicate policy, uint64_t ticket);
```

| Meo type | C value and output slot element | Rule |
| --- | --- | --- |
| Fixed-width integer | Corresponding `intN_t` or `uintN_t` | Preserve width and signedness. |
| `float32`, `float64` | `float`, `double` | Use the ordinary Meo floating-point rules in both build modes. |
| `bool` | `_Bool` | The status and Boolean answer occupy separate slots. |
| `char4` | `uint32_t` | Require a Unicode scalar, excluding surrogates and values above U+10FFFF. |

The runtime checks native `char4` input before the handler runs, inside
the callback's exception boundary. Invalid input causes a stop with the
output untouched. Fatal propagation waits for native cleanup. The provider
result is checked after ticket expiry. `uint32` has no Unicode restriction.

A provider may invoke the callback repeatedly and sequentially on the
original thread with the live ticket and a writable output slot of the
declared type. Status zero commits the answer, including zero or `false`.
One means stop immediately and ignore the unchanged slot. Map stop to
the provider's documented abort path, complete all native cleanup and
return. Neither the callback nor the ticket may escape. No owner, managed
pointer, borrowed address or callable value is transferred to C.
Only the provider can ensure output storage is valid, stop is honored
and native access ends before return.

The [runtime](../../runtime/concurrency/task_runtime/02_meo_reply_runtime.inc)
matches a fresh ticket against the active thread before consulting managed
state. It checks runtime, task, owner and exception boundaries. Foreign
threads and stale tickets receive stop. Nested calls and invalid entry
on an active ticket stop that scope. An atomic guard prevents implicit
task polling from switching stacks. Cancellation checkpoints still run.
The compiler checks the handler graph independently of the runtime guard.

The callback contains exceptions, cancellation, allocation failure and
fatal unwind locally. A pending failure prevents further handler entry.
After the provider returns, the runtime expires the ticket before forwarding
the original failure to Meo. No jump bypasses native cleanup. The provider
must not block waiting for a queued handler. General C function pointers,
retained synchronous handlers and foreign-thread execution remain unsupported.
`NativeCallback` still reports queue admission and dispatches separately.

#### Ordered reply ABI

For `c_reply<(borrow bytes), int64>` the callback type is
`int (*)(uint64_t, const uint8_t *, uint64_t, int64_t *)`.
The provider keeps storage readable, stable and free of concurrent writes
through dispatch. A zero count permits null. Length must fit `int64`,
address addition must fit the target, and the answer must be aligned and
disjoint from the input. Only the provider can guarantee the actual extent.
The stack descriptor references the original bytes and active ticket.
No payload is allocated or freed by Meo. Invalid input or indexing stops
the reply and discards its answer and edits. The descriptor expires before
C regains control. Choose an explicit copy when stability cannot be
guaranteed across the handler. Never use either mode with invalid storage.


The [ordered form](syntax.md#ordered-synchronous-replies) keeps the same
ticket, task, thread, atomic guard, cleanup and failure rules. For example,
a provider returning its own status can ask a two-input predicate.

```c
int64_t decide(int64_t seed,
               int (*policy)(uint64_t ticket, int64_t left, int64_t right, _Bool *out),
               uint64_t ticket);
```

The final provider parameters are always the exact function pointer
and ticket. The callback receives the ticket first, the following input
groups in order and one output group last. No variadic arguments or
generic function pointer casts are permitted.

| Logical slot | Input group | Output group |
| --- | --- | --- |
| Scalar | Exact C value as above | Writable pointer to that C type |
| Verified record | Native struct by value | Writable pointer to that struct |
| Copied text | `const uint8_t *, uint64_t length` | `uint8_t *, uint64_t capacity, uint64_t *written` |
| List or set | `const T *, uint64_t count` | `T *, uint64_t capacity, uint64_t *written` |
| Map | Separate key and value arrays, each with a count | Key buffer and capacity, value buffer and capacity, one `uint64_t *written` |
| List of plain text records | `const struct meo_utf8_view *, uint64_t view_count` | Unsupported |
| Embedded scalar rows | Flat scalar array and count, then `const uint64_t *lengths, uint64_t rows` | Unsupported |
| Weak class | `uint64_t` ID originally supplied to this provider | Only as an element of an authorized ID array |

The 32-position limit applies to each expanded prototype separately.
List elements use their scalar or verified native record layout. String
elements use `struct meo_utf8_view` with `const char *bytes` and
`size_t length`. ID arrays use `uint64_t`. A provider list becomes a
read-only ID array and count. Row lengths sum exactly to the flat count.
Empty rows are valid. No descriptor can point to another descriptor.

A [plain text record](syntax.md#ordered-synchronous-replies) uses an
`record` declaration with non-null `string` fields. This
special input form is available to an ordered reply as a list of rows.
The C prototype takes a flat array of views in row order, then field
declaration order. The ordered reply carries no record headers or
per-row counts. Count every view against the entry limit. Reject an
incomplete final group. A null
pointer with zero length denotes an empty string. No field can be absent.
Charge the view array, logical Meo record storage and UTF-8 bytes to
one budget, including any other arrays and text in the dispatch.
This form shares 1 MiB by default. Validate all ranges and UTF-8 before
construction. Put each zeroed record in the tracked list before the first
field copy so the ordinary record destructor can release a partial row.
No managed struct layout crosses the C interface.

1. Validate records against the actual target headers. A complete record
   may occupy at most 8,192 bytes. The sum of direct input records and
   the answer is at most 20,480 bytes. Larger data needs an explicit
   adapter. A build-time task stack check covers the bridge estimate.
   The provider and handler are responsible for their own call depth. Existing member, extent, offset,
   alignment and identity checks apply recursively. Pointers, bitfields,
   unions, flexible arrays, managed fields in a direct C value and
   unverified layouts need adapters. Field copies never use padding as data.
2. By default the combined text input and answer budget is 1,048,576 UTF-8
   bytes per callback. Preserve embedded NUL. Validate and materialize
   independent inputs before the handler. A zero-length range can use
   null. The caller owns the output buffer and a separate aligned length
   slot. Stage the complete answer, check capacity and cancellation, then
   publish bytes and length. Capacity failure leaves both untouched.
   There is no length probe, implicit retry or truncation. Input and
   output bytes may overlap because all input reads finish first.
3. By default copy at most 1,024 elements per array, with a separate
   1,048,576-byte aggregate array budget unless the dispatch includes
   a plain text record list as described above. Optional `limits(bytes, entries)`
   immediately after the ordered marker sets a single payload allowance
   shared by arrays, text and staged answers per dispatch. Each argument
   is a positive integer literal. The maxima are 16,777,216 and 65,536.
   The separately live provider ID arrays share a call-level byte allowance
   of the same size. Metadata, managed storage capacity and weak controls
   use additional memory. These are payload limits, not heap quotas. Map
   counts must match. Reject duplicate map keys and set entries.
   Count and address arithmetic, alignment and null checks precede
   array reads. Native code guarantees readable, stable ranges through
   the copy and writable output storage through completion. The runtime
   cannot verify the actual extent of foreign storage.
4. Each weak provider argument registers a separate call-only ID in
   the typed stack frame. IDs and tickets share a non-recycling serial.
   C may echo an ID for a matching input during this call. It must never
   retain or forward it. Matching resolves only a weak observation.
   Normal weak reads revalidate the target. Neither a managed address
   nor its control block is a native argument. Stale, wrong-class and
   unknown IDs cannot reach the handler.
5. The dispatch scratch scope tracks materialized strings, snapshot
   owners and weak controls. Drop them on normal and rejected paths
   or unwind to the callback boundary on failure. The entry owns any
   staged string answer until commit or discard, including cancellation
   at the exit checkpoint. Retire the active ticket before releasing
   argument observations or forwarding a pending exception. No cleanup
   step needs another allocation.
6. A Boolean output handler receives a fresh private collection. The
   bridge stages all elements in order before publication. Map capacities
   are independent. All output buffers and the written count must be
   disjoint, correctly aligned and writable. On rejection, throw or
   cancellation every buffer and the count retain their prior contents.
   An ID output selects a live matching individual registration. C cannot
   keep it beyond the provider call.
7. For larger streams use an explicit [chunk adapter](../../tests/fixtures/reply18/provider.c).
   Submit complete UTF-8 scalars only. The provider must handle a split
   scalar between reads, require forward progress, stop at the first error
   and commit its own unpublished staging only at end of input. A successful
   individual reply cannot roll back an earlier one.

The experimental iOS Simulator host uses a separate, fixed lifecycle bridge,
not the general C callback ABI described here. It invokes `main()` during
UIKit launch and optional entry-module lifecycle hooks synchronously on the
main thread. Hooks are plain top-level `void` functions with no parameters;
the Objective-C delegate calls generated C wrappers and retains no Meo closure
or callback state. iOS Simulator builds can also compile user-provided
Objective-C `.m` shims against UIKit and Foundation; Meo calls their
C-compatible functions through validated headers and the existing `unsafe`
native-call boundary. This does not add direct Objective-C method syntax,
callback function-pointer parameters, callbacks from foreign threads, or
general retained callbacks.

The binding must specify how a callback reports failure to its particular C
API. An adapter catches Meo errors before returning across C, records the error,
and returns a documented C error value when the API supports one. For a `void`
callback, reporting the recorded error after the enclosing call returns is
only valid if the API contract permits the native operation to continue. C may
already have performed side effects. If no safe failure behavior is specified,
do not expose that callback signature.

Retained callbacks need a separate registration object and native API contract.
Unregistration must prevent new invocations and establish that all invocations
which could access adapter state have completed before that state is released;
a counter alone cannot close a race with a callback that has not entered yet.
Registration failure, immediate callbacks during registration, concurrent
unregistration, callbacks attempting to unregister themselves, and shutdown
all need defined behavior and tests. Foreign-thread dispatch must not access
the Meo heap directly; any queued design needs bounded capacity, explicit
overflow and error behavior, and cleanup when its owning context shuts down.
APIs that cannot establish quiescence cannot use this retained-callback design.
