# Using C libraries from Meo packages

> **Status:** current · **Authority:** engineering review · **Owner:** compiler and package tooling

**Recommendation.** Fix the cases where a valid package fails in the editor
or in the installed toolchain, and where an invalid package can link. Then
make the common C library patterns easier to express safely. Use SQLite and
zlib as working examples throughout. Neither library needs a compiler special
case for the paths tested here.

The [Phase 14 roadmap](../roadmap.md#phase-14--c-interoperability) records
the six completed milestones and their acceptance tests.
[Phase 15](../roadmap.md#phase-15--generating-c-bindings-for-third-party-packages)
plans reusable binding generation and verification through independent packages.
The [V1 rules](../language/specification.md#which-rule-governs),
[unsafe responsibilities](../language/io-and-native.md#unsafe-responsibilities)
and [native package contract](../language/native-packages.md#phase-10-native-package-contract)
still govern. No language, manifest, ownership or ABI change is approved here.

## Evidence from real projects

**Update.** [Phase 14.1](../roadmap.md#141--make-analysis-and-installed-builds-agree)
resolved the first two findings below. The [before and after measurements](../records/phase-14/native-projects.json)
cover eight offline projects per host. The observations below describe
the earlier implementation. [14.2](../roadmap.md#142--check-declarations-against-c-definitions)
checks reachable source bindings against the defining units, including
the missing-include case. [Source-only validation headers](../language/native-packages.md#source-only-validation-headers)
now supply shared record declarations without a dummy library. Selected C units may no longer supply another package's reachable
source binding. See the [unit rules](../language/native-packages.md#independent-c-units-and-embedded-providers).

I used `meo create cli`, `meo check`, `meo run` or `meo build`, and the
[stdio language server client](../../tests/harness/lsp_client.py) on the
Phase 13 working tree based on `716bb22`. Windows x64 used the development
build. WSL Linux x64 used the [13.15 archive](../roadmap.md#1315--verify-the-shipped-developer-workflow)
and Ubuntu static archives for SQLite 3.46.1 and zlib 1.3.1. macOS was
reviewed in source only. These were focused compatibility probes. The full
platform, allocation failure and sanitizer matrix below is future work.

| Finding | Observation | Consequence |
| --- | --- | --- |
| Prebuilt libraries disagree with analysis | A Windows COFF function returned 9. Both `check` and LSP reported `external functions are not supported in package builds`. The same function supplied by `source` and `units` passed all three paths. Linux SQLite and zlib reproduced the prebuilt diagnostic. | A package author gets a false error on working code. |
| Installed Linux toolchain fails strict validation | The bundled Clang wrapper supplies `--ld-path` during `-Werror -c`. Header validation stops on the unused linker option, before checking the binding. | A successful ordinary CLI smoke test missed a broken installation path for third-party packages. |
| A separate C unit can disagree with its declared ABI | A Windows project declared `int unit_value(int)` and defined `double unit_value(double)` in a unit without including the declaration. The build linked. Including the shared header made Clang reject it. The bad binary was never run. | A matching symbol name does not establish a compatible call. |
| Header-backed types are coupled to library selection | On Windows a tagged struct worked with a supplied header and archive. With `source` plus `units`, even an opaque tag caused a request for `--c-header`. The [mixed provider rules](../language/native-packages.md#r1-mixed-native-providers) require a nonempty linked symbol list to add headers. | A package providing all its functions in its own units has no straightforward way to declare a validation-only type header. |
| Raw pointer types and counts are separate promises | Windows accepted a raw pointer originating as `Db *` for a `Stmt *` parameter and passed count 99 with a two-byte buffer. The test C functions ignored both addresses. A mismatched release on an owned `Db` was rejected. | The existing unsafe contract permits mistakes that a safer binding could catch before C runs. |

On Linux, setting `MEO_CLANG=/usr/bin/clang` or using a temporary copy of
the bundled wrapper that omitted `--ld-path` only for `-c` allowed the
same projects to run. SQLite prepared `SELECT 6*7` in memory, stepped,
returned 42 and closed both owners. zlib computed CRC-32 of `abc` as
891568578 and round-tripped the three bytes through `compress2` and
`uncompress`. Repeating the rejected bundled builds preserved the SHA-256
of each previous executable. No wrapper in the repository or release
archive was modified. The probes establish interoperability on these
paths, not a proof of leak freedom inside a third-party library.

### Smallest real-library reproduction

On Linux x64, use the extracted `meo` to run `meo create cli zprobe`.
Copy the matching target files `zlib.h`, `zconf.h` and `libz.a` into the
new package root. Append the following section to `meo.toml`.

```toml
[native]
headers = ["zlib.h"]
libraries = ["libz.a"]
```

Replace `src/zprobe/main.meo` with the following program.

```meo
module zprobe;
import std.console { print };

extern "C" c_unsigned_long crc32(c_unsigned_long v_crc,
    c_in uint8[] v_in, c_unsigned_int v_size);

void main() {
    unsafe {
        NativeBuffer s_data = new NativeBuffer(3);
        s_data[0] = 97;
        s_data[1] = 98;
        s_data[2] = 99;
        print(crc32(0, s_data, 3));
    }
}
```

From the package directory, run `meo check` and `meo run` with the
extracted compiler and no `MEO_CLANG` override. Open the same source in
the language server. The acceptance criterion is a clean check, no
diagnostic on `crc32` and program output `891568578`. The checked-in
regression should also use a tiny local archive so that normal verification
does not depend on downloading zlib.

## What to keep

- [Imports](../language/syntax.md#initial-c-interoperability-milestone)
  support fixed-arity C functions, scalar types, 17 C integer aliases,
  scoped pointers, typed arrays, strings, tagged structs, opaque handles
  and pointer slots. Header validation checks types and layouts.
- [NativeResource](../language/syntax.md#native-resource-ownership) already
  supports deterministic release, owned outputs, conditional consumption,
  explicit transfer and ordered dependencies within an object.
  [NativeView](../language/syntax.md#bounded-native-views) tracks invalidation
  for supported owners. Extend these mechanisms before introducing others.
- Packages have [inline fragments and independent C units](../language/native-packages.md#independent-c-units-and-embedded-providers),
  prebuilt libraries, target-specific paths, reachability and provider checks.
  `source` and `sources` enter the generated translation unit. `units` compile
  separately. A static inline function worked as a source fragment. That
  does not make it an external symbol of a precompiled library.
- [C exports](../language/syntax.md#c-library-exports) already have contexts,
  status reporting, output parameters, owned results and release functions.
  Preserve [ABI v2 clients](../language/io-and-native.md#abi-v2-compatibility-baseline).
  The main need here is calling C from Meo. Exposing arbitrary callbacks,
  pointer graphs or generic Meo objects to C is outside the current export
  contract and would need a separate design.

## Delivery order

### 1. Make working bindings usable in the editor and the installed compiler

1. Add small, offline, created-project fixtures for prebuilt, inline,
   independent-unit and mixed providers. Give all four the same Meo API.
   Include a dependency package and an application, plus wrong arity,
   missing `unsafe`, missing provider and conflicting header controls.
2. Fix the package rejection in [generate_source](../../compiler/src/core/compiler.c#L305).
   Distinguish a semantic analysis request from a build that lacks native
   validation. Preserve the rejection for unsupported build hosts.
   [Analysis](../../compiler/src/core/analysis.c#L785) must still check
   declarations, borrow rules, ownership and calls without invoking C tools,
   writing files or executing package code. Test unsaved changes through LSP.
3. In the [Linux toolchain wrapper](../../scripts/package_posix_toolchain.py#L257)
   pass compile and link options only to the phases that consume them.
   Keep [strict header checks](../../driver/toolchain/clang_linux.c#L88).
   Test object compilation, header validation, partial linking, executable
   linking and shared-library output. Keep genuine C warnings visible.
4. Extend the [extracted candidate test](../../tests/harness/check_release_candidate.py)
   with a target-matched prebuilt fixture and header, no ambient Clang and
   no development-tree fallback. Verify the previous release and debug
   artifacts survive a rejected rebuild. Report the Meo declaration,
   native header or unit and first Clang failure together.

**Exit test.** The same well-formed package has no false editor errors and
runs after extraction. A mismatched header fails the native build. A bad
Meo call fails during analysis. No native validator runs while typing.

### 2. Make the C declaration and the implementation agree

1. Trace each imported function to its package, C name, source location,
   target and provider kind. Reuse the existing [manifest](../../driver/common/package_manifest.c#L152),
   [input selection](../../driver/common/package_native.c#L391) and
   [symbol checks](../../driver/common/native_symbols.c). Keep one build plan
   for build, run, debug, tests and library output.
2. Define a way for a package to provide a validation-only type header,
   independent of its choice of linked functions. Preserve existing
   `linked_symbols` meaning. Require a design decision for new manifest keys.
3. For new checked C units, feed the same self-contained contract header
   to the Meo-side Clang check and the defining C translation unit, with
   identical target options. Verify the externally visible definition,
   including qualifiers and calling convention. Avoid injecting the entire
   generated runtime or unrelated headers into third-party sources.
4. Audit existing units and supply migration diagnostics before enforcing
   the contract on older packages. Reject missing or duplicate definitions,
   mismatched typedefs and missing declarations. Never execute a provider
   to discover its symbols. Prebuilt binaries still require an author
   guarantee that the selected header matches the binary.

**Exit test.** The conflicting `unit_value` example fails before publication
even if its author forgets the include. A source-only package with an
opaque handle and a complete tagged struct works without a dummy library.

### 3. Make binding mistakes easier to prevent

1. Keep a pointer’s declared type, constness and origin through typed
   borrows and slots. Start with diagnostics where the origin is known.
   Preserve explicit raw `NativePtr` escape hatches under `unsafe`. Changing
   the [erasure rule](../../compiler/src/lowering/emit_c_construction.c#L522)
   for existing code requires approval.
2. Prototype checked buffer contracts in package wrappers first. Express
   bytes versus elements, offset, input length, writable capacity and
   returned count separately. Check bounds after argument evaluation and
   before native entry. Preserve alias identity, NULL versus present-empty,
   checked conversions and the [scoped borrow rules](../language/syntax.md#typed-byte-array-pointers).
   Validate output counts before publishing data. A post-call check cannot
   undo an overrun by a misbehaving provider.
3. Give every acquisition a documented error-path owner. Distinguish
   release that consumes on every return from a close that can fail and
   leave the handle live. The [existing status release](../language/syntax.md#status-returning-releases)
   disarms before calling C. Do not reuse it for retryable close. Prefer an
   adapter with guaranteed final disposal. Any new policy must define
   explicit retry, automatic cleanup and the terminal failure path first.
4. Exercise multiple child resources whose lifetime depends on a parent.
   Start with the [existing field dependency rules](../language/syntax.md#resource-dependencies)
   and a package-owned registry. Evaluate more general relationships only
   if a real package cannot enforce child-before-parent cleanup.
5. Standardize error capture in package adapters. Save `errno`,
   `GetLastError()` or vendor-specific details at the failing call before
   conversions, cleanup or a worker handoff. Follow the
   [console adapter](../../stdlib/console/native/console.h) and
   [native result rules](../language/native-results.md). Return operation
   and close errors separately, preserve partial progress, and avoid
   publishing partially converted data.
6. Keep private lifetime checks in semantic analysis. Share one checked
   call description between diagnostics, analysis and C emission. Preserve
   existing [resource flow](../../compiler/src/ownership/sema_resource_flow.c)
   and registration of eligible outputs before fallible conversion.
   The raw-pointer and buffer probes above are unsafe contracts today.
   New annotations or changed acceptance rules need a design decision.

**Exit test.** Wrong handles and excessive lengths fail on the checked
path before C observes them. Failed construction, replacement, close and
cancellation preserve exactly one release obligation per live handle.

### 4. Reduce the cost of writing and shipping bindings

1. Document the supported subset with one ordinary package per arrangement.
   Reconcile the older C-source deferral in [I/O and native interop](../language/io-and-native.md#supported-native-forms)
   and [syntax](../language/syntax.md#native-calls-and-build-inputs) with
   [independent units](../language/native-packages.md#independent-c-units-and-embedded-providers).
   Keep historical evidence unchanged.
2. Define package-relative include roots, a small set of target-specific
   preprocessor definitions and explicit platform libraries or frameworks.
   Reject path escapes and conflicting inputs. Keep build scripts, arbitrary
   compiler flags and automatic downloads outside the package format.
3. Add an opt-in inventory of resolved native inputs, target, toolchain,
   header dependencies and hashes. The [local lock](../../driver/common/package_lock.c#L34)
   records package paths and edges. Existing [tests](../../tests/fixtures/package_independence_tests.py)
   allow native sources to change under `--locked`. Preserve that behavior
   for editable projects and distinguish release pinning from build-time
   validation and runtime dynamic loading.
4. Test deployment from an empty directory. Identify redistributable native
   files explicitly, detect basename conflicts and missing dependencies,
   and report loader requirements. Keep [platform differences](platform-support.md)
   visible, especially Windows DLL discovery, Linux shared object paths
   and macOS install names. Validate archive support separately per build mode.
5. Prototype an **offline, opt-in binding generator** using the configured
   target Clang, headers and defines. Generate ordinary reviewable Meo
   declarations, source locations and an unsupported-item report. Regenerate
   deterministically and show differences when a library changes. Require a
   human to supply ownership, retention, blocking and release policy.
   Keep generation out of LSP and the default build.

**Exit test.** A second package can use the generated binding without knowing
the machine on which it was generated. Removing or changing a required
library gives a specific diagnostic. No dependency installation is triggered
by opening a project.

### 5. Expand the directly representable C subset selectively

#### Verified C types in Phase 14.5

The approved [import aliases](../language/syntax.md#explicit-c-binding-names)
reuse `as` for local type and function names. The [parser](../../compiler/src/frontend/parser_external.c)
keeps the quoted C spelling separate. [Analysis](../../compiler/src/sema/sema.c)
checks local lookup, C collisions and the whole ownership contract.
The [C writer](../../compiler/src/codegen/c/emit_c.c) can forward-declare
tags. It waits for the selected header before checking a prototype that
needs a typedef. The caller and definition use the original C type.
A successful `meo check` alone cannot establish vendor layout or linkage.

| Target | C data model | `~0UL` at inspection | Provider and alternate calling convention exercised |
| --- | --- | --- | --- |
| Windows x64 | LLP64 | unsigned 32-bit, 4294967295 | COFF archive, DLL, SysV x64 behind a Windows C entry point |
| WSL Linux x64 | LP64 | unsigned 64-bit, 18446744073709551615 | ELF archive, shared object, Microsoft x64 behind a SysV entry point |
| Experimental macOS arm64 | LP64 | unsigned 64-bit, 18446744073709551615 | Mach-O dylib, `preserve_most` behind an ordinary C entry point |

The following acceptance cases apply independently on all three targets.
Only the first three rows add direct Meo spelling. All others use existing
ownership forms, optional tooling or explicit adapters.

| Form and regression | Accepted and verified | Rejection or containment |
| --- | --- | --- |
| [Named tag](../../tests/harness/lsp_rename_tests.py) | `Sample as "struct VendorPoint"` keeps its tag across rename | Empty tag, bare external rename and edits inside the quoted token fail |
| [Typedef and record identity](../../tests/harness/native_alias_tests.py) | `Point as "VendorPoint"` follows a typedef chain to an anonymous record, including by-value results and nested fields | Two bindings for one underlying record, union substitution, incomplete values, macros and changed field types fail |
| [External symbol](../../tests/harness/native_alias_tests.py) | `movePair` calls `vendor_translate` through selected C inputs. The linked client retains its Meo source location | Non-identifiers, competing package aliases, conflicting signatures and names shared with a typedef fail |
| [Enums, flags and macros](../../tests/harness/native_constants_tests.py) | Target Clang evaluates negative enumerators, unsigned masks and narrow casts. Generated assertions check the expression type and value | Width, signedness and value drift fail. Function macros and floating expressions cannot enter this integer workflow |
| [Nested fixed arrays](../../tests/fixtures/arrays145/adapter.c) | Explicit by-value copies with checks of count, element type, stride, size, alignment and offsets | Wrong field mapping, packing, dimensions or order fail before use |
| [Typed members and output slots](../../tests/harness/native_lifetime_tests.py) | A C accessor checks a child with a live parent. Owned slots retain a matching release and children close first | Wrong pointee, wrong mutability, capture and direct typed pointer fields fail. The C side remains responsible for any erased raw pointer |
| [Synthetic SDL 3-style events](../../tests/fixtures/adapters145/events.c) | Decode the common tag in C and copy the active payload into a value. The queue is released on close or throw. Copies survive close | Invalid tags or codes produce a sentinel with empty fields. Packed metadata, bitfields, flexible storage and globals stay private |
| [Fixed C adapters](../../tests/harness/native_adapters_tests.py) | Inline, macro, variadic and alternate-convention functions run behind fixed signatures | Replacing the public signature with a variadic declaration fails without replacing the executable |
| [C++ boundary](../../tests/fixtures/adapters145/bridge.cpp) | A C entry point converts exceptions to status codes. A subsequent call succeeds | Typed and unknown exceptions unwind the scoped lease before return. No C++ exception crosses Meo |
| [Frozen ABI v2](../../tests/harness/native_frozen_clients.py) | Compile the original C and C++ consumers with the original header before building the current library | The clients check error statuses and unchanged outputs on failure |

No SDL installation or external event loop is involved. These tests establish
the behavior of the supplied adapters. A package author must still verify
the lifetime of borrowed pointers, allocation and release pairing, and
exception boundaries in any third-party implementation.

### 6. Separate queued notifications from synchronous callbacks

1. The [retained callback](../language/syntax.md#retained-native-callbacks)
   accepts a specific registration shape. The production [runtime](../../runtime/concurrency/retained_callback_runtime/00_meo_retained_callback_runtime.inc)
   queues four `int64` messages. A successful post means admission, not a
   handler result. First evaluate copied, bounded event records with explicit
   backpressure, stop, drain and exactly-once acknowledgement.
2. For functions requiring an immediate answer, keep C on the calling
   thread. Let an adapter fill a bounded native buffer, return a status or
   expose pull-based iteration. Copy results to Meo while still valid.
   Use the existing [worker and readiness contracts](../language/native-results.md#36-async-completion)
   for blocking and cancellable operations.
3. Use the [synchronous scalar reply](../language/io-and-native.md#synchronous-callback-feasibility)
   only for an immediate application decision with a defined stop result.
   The [SQLite provider](../records/phase-16/synchronous-replies.md) meets
   that contract. Require same-thread and active-call checks, no retention,
   no reentry, no indirect suspension and no unwind across C. Contain
   errors until native cleanup is complete.

**Exit test.** Cover queue full, post during start, failure, unregister
during a callback, late acknowledgement, cancellation and shutdown. A
provider that keeps a context after final acknowledgement violates the
unsafe contract. The runtime cannot make arbitrary C code leak-free.

## Packages that should prove the design

| Package | First working path | Hard case to test before calling it usable |
| --- | --- | --- |
| zlib | [One-shot compression and decompression](https://www.zlib.net/manual.html) with typed byte arrays and mutable length slots | Check capacity and actual bytes written, short output and overflow. Keep streaming state in an opaque adapter until its pointer lifetimes are represented. |
| SQLite | Open in memory, prepare, step, read a scalar, finalize, close | [Open](https://www.sqlite.org/c3ref/open.html) can return an owned connection even on failure. Register every returned handle. [Close](https://www.sqlite.org/c3ref/close.html) can leave a busy connection live. Test outstanding statements and failed finalization separately. |
| SQLite text and blobs | Use an adapter to ask SQLite to [copy bound data](https://www.sqlite.org/c3ref/bind_blob.html). Copy counted [column data](https://www.sqlite.org/c3ref/column_blob.html) before invalidation. | Distinguish SQL NULL, empty data and embedded NUL. Step, reset, conversion and finalization can invalidate previously returned pointers. |
| SDL 3 | Decode a synthetic [SDL_Event union](https://wiki.libsdl.org/SDL3/SDL_Event) in C into a tagged Meo record. | Check event type, embedded data lifetime, platform layout and resource teardown without a window. |
| libcurl | Wrap [option-specific calls](https://curl.se/libcurl/c/curl_easy_setopt.html) with fixed C signatures. Test a [write callback](https://curl.se/libcurl/c/CURLOPT_WRITEFUNCTION.html) against offline data. | Return the accepted byte count synchronously. Verify short writes, abort, cancellation and final access without a live network request. |

The original review exercised only SQLite scalars and zlib. The
[Phase 14.6 verification](../roadmap.md#146--separate-queued-notifications-from-immediate-c-replies)
adds real SQLite text and blob lifetimes, offline libcurl file transfers
and a synthetic SDL-style union. No window or SDL installation is required.
The [callback guidance](../language/native-packages.md#native-notifications-and-immediate-replies)
separates deferred delivery from the immediate C write result.

## Release and memory requirements

- Use ordinary dependency packages with public Meo wrappers and private
  `extern "C"` calls. Keep library policy out of the compiler and runtime.
  Put shared build logic in `driver/common` and platform mechanics in
  `driver/host`. Avoid exceptions for standard package names.
- Run created projects on Windows x64, WSL Linux x64 and experimental
  macOS arm64 sequentially. Cover normal, debug, test and installed
  workflows. Include ABI v2 C and C++ clients and the existing
  [opaque pointer](../../tests/fixtures/native_opaque_pointer_tests.py),
  [resource flow](../../tests/fixtures/native_resource_flow_tests.py) and
  [owned output](../../tests/fixtures/native_owned_out_tests.py) suites.
- Track Meo allocations and C allocations, handles, callbacks and leases
  separately. Verify zero outstanding tracked resources, exactly one
  release per acquired owner, no stale copyback, no retained compiler
  graphs or workers and no cross-boundary unwind. Include rejection,
  exceptions, partial initialization, allocation failure, aliases and
  cancellation. A clean Meo heap alone cannot prove native cleanup.
- Preserve the first diagnostic and previous published artifacts. Use
  sanitizers where supported, document exclusions and require separate
  authorization for any stress or live network work.
- Compare clean build time, generated C size, executable size, bytes copied
  and minimum required handwritten C against the baseline. Record packaging
  cost separately from compiler size. Do not bundle another toolchain for
  binding generation without measuring it first.

**First review point.** Finish steps 1 and 2, reproduce both real libraries
from an extracted release, then choose the first additions from steps 3–5.
Keep general synchronous callbacks behind their own design review.
