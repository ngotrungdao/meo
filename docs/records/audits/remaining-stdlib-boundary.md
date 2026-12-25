# Phase 9 research — What remains between Meo core and std

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

Follow the [Phase 9 checklist](../../history/legacy-roadmap.md#phase-9--independent-standard-library-apis)
for tasks, dependencies and verification. This audit explains the decisions.

**Decision proposal against 7e8137e, standard library revision 30.** Phase 8,
R1–R9 and the recorded L milestones remain complete on their original terms.
This plan sets a stronger maintenance goal. A library author should be able to
add a method that uses existing runtime capabilities, change its algorithm,
and test both with the same installed compiler. Only a change in a language
guarantee or a missing general capability should need compiler work.

Start with `string.contains`. It takes a second counted string, returns a
Boolean, and already has a package implementation. It exercises the difficult
parts of lookup and borrowing without introducing a new owner. Follow it with
`trim` to prove that the design also handles a managed result. Keep the current
call syntax, including programs with no explicit imports.

## What the experiments found

[The boundary probe](../../../tests/harness/audit_std_boundary.py) copies the
compiler and sibling library into a temporary directory. Each removal is
independent. The control emitted C for all 13 programs. Windows x64, Linux
x64 under WSL and macOS arm64 produced the same results with the
[retained 9.1.1 installations](../phase-9/phase-9-baseline.md#911--compiler-and-standard-library-pairs).

| Change in the disposable installation | Programs that emitted C | What changed |
| --- | ---: | --- |
| Remove `text/native/operations.h` | 12/13 | Only the live trim failed. The uncalled trim still compiled. |
| Remove `textcase/native/unicode_case_data.h` | 12/13 | Only uppercase failed. |
| Remove the entire private `textcase` directory | 7/13 | Integer formatting, integer interpolation, trim, uppercase, list join and the unused explicit text import all failed. Removing `text` had the same result. |
| Remove `native` | 11/13 | Explicit native and text imports failed. Calling `NativeBuffer.readUtf8` without an import still worked at emission. |
| Remove the entire library | 6/13 | Empty main, byte length, checked numeric conversion, Boolean formatting, uncalled trim and implicit buffer decoding still emitted C. |
| Put invalid syntax in the text or native API file | Two pairs | An explicit import exposed the error. Implicit trim and buffer decoding respectively bypassed those files. |

There are three different dependency decisions. The compiler knows which
methods exist before it loads their implementations. Resolving a package
validates its declared dependencies. Selecting native code then reads only
the needed files and blocks. A missing declared package and an unused
implementation file therefore produce different results. Preserve validation
of explicit imports, even unused ones, as required by [L8.4](v1-library-baseline.md#l84-unused-imports).

Two additional controls explain why moving the bodies alone falls short.

* Adding `public int64 probeLength(string v_s)` to the installed text API
  made `t.probeLength("abc")` compile. With the same import,
  `"abc".probeLength()` failed with `unknown string method`.
* Both programs created a 30-byte string with `"abc".repeat(10)`, imported
  the same package, and checked for 30. The [allocation probe](../../../tests/fixtures/allocation_probe.c)
  counted **one attempt** for the whole program using `v_s.byteLength()`
  and **three** using the new function returning `v_s.byteLength()`.
  Both ran successfully with runtime validation. This measures one owned
  local and one wrapper. It does not establish a cost for every function,
  literal or optimized executable. Two extra fallible operations matter
  even when the output is identical.

Reproduce with a fresh installation and a C99 compiler configured for the host.

```sh
python3 tests/harness/audit_std_boundary.py --compiler /path/to/meoc --cc /path/to/clang
python3 tests/harness/runtime_selection.py --compiler /path/to/meoc --cc /path/to/clang
```

The first command is observational. It requires the controls to succeed and
prints diagnostics for the altered installations so later designs can change
those outcomes. Only the allocation comparison compiles and runs its generated
C. The second command is the existing [dependency suite](../../../tests/harness/runtime_selection.py).
It passed on Windows, WSL and macOS, including selection and omission,
static initialization, package selection, Unicode lookup and four executable
controls. All three hosts used the retained 7e8137e compiler and stdlib
revision 30. These checks are a research baseline. Full compatibility,
allocation sweeps, ABI and sanitizer runs remain implementation gates.

### Phase 9.1 comparison record

The inputs are the [retained compiler and stdlib pairs](../phase-9/phase-9-baseline.md#911--compiler-and-standard-library-pairs),
the [58-method no-import matrix](../../../tests/fixtures/string_method_tests.py),
the 13 programs in [audit_std_boundary.py](../../../tests/harness/audit_std_boundary.py),
the four [runtime selection cases](../../../tests/harness/runtime_selection.py)
and the [allocation probe](../../../tests/fixtures/allocation_probe.c).
The emitted C files are retained under `tiny/phase9/9.1.7/` in the
`windows`, `linux` and `macos` subdirectories. Mac originals are also at
`~/meo-baselines/9.1.7-7e8137e/macos/`. The WSL and macOS host SHA-256
checksums matched their local copies. The [measurement table](../phase-9/phase-9-baseline.md#917--runtime-selection-and-size-baseline)
records allocation attempts, C bytes, executable bytes, emission time and
compile/link time for each host and case.

Run these commands from the repository root. The Windows path uses the real
Python installation because its WindowsApps alias can fail in the sandbox.
On Windows, the runtime selection package-build step needed a workspace
temporary directory and an elevated run so LLD could write its temporary
executable.

```powershell
& 'C:\Users\darte\AppData\Local\Python\bin\python.exe' tests/fixtures/string_method_tests.py --compiler tiny/phase9/9.1.1-7e8137e/windows/meoc.exe --cc tiny/phase9/9.1.1-7e8137e/windows/llvm/bin/clang.exe
& 'C:\Users\darte\AppData\Local\Python\bin\python.exe' tests/harness/audit_std_boundary.py --compiler tiny/phase9/9.1.1-7e8137e/windows/meoc.exe --cc tiny/phase9/9.1.1-7e8137e/windows/llvm/bin/clang.exe
$env:TEMP = 'C:\myFiles\Projects\newlang\tiny\phase9\9.1.7\scratch'
$env:TMP = $env:TEMP
New-Item -ItemType Directory -Force -Path $env:TEMP | Out-Null
& 'C:\Users\darte\AppData\Local\Python\bin\python.exe' tests/harness/runtime_selection.py --compiler tiny/phase9/9.1.1-7e8137e/windows/meoc.exe --cc tiny/phase9/9.1.1-7e8137e/windows/llvm/bin/clang.exe --save-c tiny/phase9/9.1.7/windows
```

```sh
python3 tests/fixtures/string_method_tests.py --compiler tiny/phase9/9.1.1-7e8137e/linux/meoc --cc /usr/bin/clang
python3 tests/harness/audit_std_boundary.py --compiler tiny/phase9/9.1.1-7e8137e/linux/meoc --cc /usr/bin/clang
python3 tests/harness/runtime_selection.py --compiler tiny/phase9/9.1.1-7e8137e/linux/meoc --cc /usr/bin/clang --save-c tiny/phase9/9.1.7/linux
```

On macOS, stage the scripts and referenced fixtures with their
`tests/harness` and `tests/fixtures` layout, including
`test_support.py`, `allocation_probe.c`, `unicode_case_queries.meo`
and `unicode_case_probe.c`. Then run from that staged root:

```sh
python3 tests/fixtures/string_method_tests.py --compiler ~/meo-baselines/9.1.1-7e8137e/macos/meoc --cc /usr/bin/clang
python3 tests/harness/audit_std_boundary.py --compiler ~/meo-baselines/9.1.1-7e8137e/macos/meoc --cc /usr/bin/clang
python3 tests/harness/runtime_selection.py --compiler ~/meo-baselines/9.1.1-7e8137e/macos/meoc --cc /usr/bin/clang --save-c ~/meo-baselines/9.1.7-7e8137e/macos
```

All three hosts passed 58 isolated string calls, 73 rejection diagnostics
and the combined interaction program. The package removal matrix, invalid
API behavior and added declaration results matched across hosts. The wrapper
used three allocation attempts versus one for direct `byteLength()` with
the same input and import graph. Runtime selection passed dependency,
native package, Unicode and four executable checks. Its four allocation
counts were 0, 11, 12 and 14 on every host.

The reference targets are Windows x64, Linux x64 under WSL and macOS arm64,
so C and executable sizes should be compared within a host. Timings are one
session with five post-warmup emission samples and one compile/link sample
per case. They are baseline observations, not performance thresholds.
Allocation counts use separate instrumented builds. V1 diagnostics include
file and line but omit columns. These focused checks do not replace the
full V1 compatibility, fault injection, ABI, sanitizer and leak gates later
in Phase 9.

## Where the boundary belongs

| Owner | Responsibilities | How to decide |
| --- | --- | --- |
| Language and compiler | Syntax, typing, inference, dispatch, evaluation order, checked casts, ownership, weak lifetimes, capture and escape, indexing and iteration protocols, visibility, unsafe calls, suspension, atomic and cleanup restrictions | A wrapper, generic specialization or alias must obey the same rule. |
| Core runtime | String representation and validation, scalar validity, equality and hashing, tracked allocation, embedded identity, weak expiry, mutation guards, unwinding, task and isolate execution, channel snapshots, scheduling, leases, cancellation and final acknowledgement | Breaking the rule could corrupt a value, duplicate ownership, leak storage, lose a wakeup or alter failure priority. |
| Driver and distribution | Installed root, canonical module identity, revision checks, target support, native inputs, C toolchain, locks, legacy aliases and embedding options | This layer answers where a provider comes from and how to build it. |
| Standard library | Public operations, signatures, overloads, algorithms, platform adapters, error translation, user defaults and limits | The operation can change while all the rules above stay true. Prefer ordinary Meo. Keep C where host calls or measured algorithms require it. |

The core runtime can stay in [runtime](../../../runtime).
Those headers emit C into programs. Moving files into a different folder or
linking a separate runtime would change build mechanics without settling
who owns an operation. Keep [the public compiler API](../../../compiler/include/compiler.h)
and [exported C and C++ contracts](../../language/io-and-native.md#abi-v2-compatibility-baseline)
stable throughout.

## Source inventory

### Strings and scalars

The [method table](../../../compiler/src/sema/sema_expressions.c) defines **58**
string spellings after expanding the parser macro. Only `byteLength` selects
the core provider. The current [text module](../../../stdlib/text/src/text/api.meo)
declares two public buffer conversions. The other 57 methods already use
package C implementations.

| Methods | Count | Destination and constraints |
| --- | ---: | --- |
| `byteLength` | 1 | Keep counted storage access in core, including embedded zero bytes. |
| `contains`, `containsAny`, `containsRune`, `indexOf`, `lastIndexOf`, `count`, `startsWith`, `endsWith`, `codePointCount`, `compare` | 10 | Declare in text. Preserve [code point indices](../../../stdlib/text/native/operations.h), empty patterns, nonoverlapping counts and comparison results. |
| `slice`, `trimPrefix`, `trimSuffix`, `trim`, `trimSpace`, `trimChars`, `trimLeft`, `trimRight`, `replace`, `replaceAll`, `repeat` | 11 | Declare in text. Preserve aliases, result ownership, fatal bounds failures and cleanup. |
| `parse` and `tryParse` for eight integer widths/signs, two floats, Bool and Char4 | 24 | Put grammar and signatures in text. Share checked narrowing and scalar validation with core. Keep presence distinct from zero and false. Strict calls raise the same `ConversionError` at the caller. |
| `toLower`, `toUpper`, `toTitle`, `equalFold`, `toLowerLocale`, `toUpperLocale`, `toTitleWords`, `toTitleWordsLocale` | 8 | Text owns the API and private Unicode dependency. Preserve scalar title and word title separately. |
| `normalizeNFC`, `normalizeNFD`, `normalizeNFKC`, `normalizeNFKD` | 4 | Text owns normalization. Core supplies checked, tracked scratch memory. Equality and hashing stay exact. |

The table feeds [generic discovery](../../../compiler/src/sema/sema_specialization.c),
[exception flow](../../../compiler/src/sema/sema_flow.c) and
[lowering](../../../compiler/src/lowering/emit_c_strings.c). The last stage
borrows simple locals, stages other operands, tracks outputs and sometimes
allocates scratch. The emitter also [generates a private C bridge](../../../compiler/src/codegen/c/emit_c_runtime.c)
and [loads two named providers](../../../compiler/src/core/compiler_modules.c)
after [reachability](../../../compiler/src/codegen/c/emit_c.c). Removing a
table row before these consumers share a resolved operation risks changing
inference, handler reachability or lifetime.

[Scalar methods](../../../compiler/src/lowering/emit_c_methods.c) need a split.
Keep numeric and Char4 range checks, literal context, nullable results and
enum metadata in core. Put display policy and `toString` bindings in text.
Interpolation still evaluates operands once in order and owns the builder.
Numeric appends currently name C helpers directly. Boolean and null
spellings are emitted directly. Preserve their no-package path for V1 via
the compatibility bindings. A formatter must never invoke itself through
interpolation. Include [console print](../../../stdlib/console/src/console/api.meo)
in this migration.

### Other boundaries

| Area and evidence | Remaining work |
| --- | --- |
| [Native conversions](../../language/native-packages.md#96-typed-native-conversions) | Resolved in 9.6. Only typed buffer, resource and pointer operations request the adapter. Unrelated methods and uninstantiated generic bodies leave it out. |
| [Native storage](../../../runtime/collections/embedded_runtime.h), [resource flow](../../../compiler/src/ownership/sema_resource_flow.c), [native error calls](../../../compiler/src/lowering/emit_c_builtin_receiver.c) | Keep byte bounds, busy checks, scoped views, pointer safety, independent materialization, resource transfer, close status and callback retirement. Put conversion names and failure translation in the package. A partial byte write and the [whole-range API](../../language/core-packages.md#shared-utf-8-conversions) differ. The latter must leave a short destination untouched. Keep streaming state in [std.native](../../../stdlib/native/src/native/native.meo). |
| [Collections](collection-extraction.md) and [stored lists](../../../compiler/src/lowering/emit_c_list_stored.c) | 24 table entries cover 23 names. Move the `List<string>.join` binding and helper selection to text. Keep the guard that skips arguments on absence and rechecks the weak receiver after evaluating the separator. Consider `isEmpty` and value searches after parity measurements. Keep indexed access, identity lookup, weak pruning, reserve, swap, mutation, staged set algebra and iterator registration until the same guarantees are expressible. New reductions and projections can start as ordinary functions. No general endian method exists to migrate. |
| [Network manifest](../../../stdlib/net/meo.toml), [readiness parsing](../../../compiler/src/core/compiler_modules.c), [lowering](../../../compiler/src/lowering/emit_c_builtin_receiver.c) | The package owns TCP names and socket behavior. Core still prescribes seven operation shapes. For example, an opening factory takes string and integer arguments with a possible timeout. Preserve checked creation, leases, waits, disarm and release. Test a different provider signature before extending this interface. Avoid adding a new compiler shape per protocol. |
| [Console](../../../stdlib/console/native/console.h), [process](../../../stdlib/process/native/process.h), [filesystem](../../architecture/filesystem-adapters.md) | These are already package implementations. Keep startup arguments, exit propagation, fatal reporting and generic worker and event services in core. Document the process adapter's direct `meo_process_set_exit_code` and `meoHost*` dependencies together with [readiness services](../../../runtime/async/readiness_runtime.h). Keep console encoding, process tree cleanup and file rollback in the packages. |
| [Runtime owners](../../../compiler/src/core/compiler_modules.c) and [language declarations](../../../compiler/src/frontend/parser.c) | Four fixed native owners remain. Keep buffer, view, resource and callback lifetime operations, including `runAsync`, `waitReady` and `dispatchAsync` effects. Retain the ten language exceptions and `ChannelStatus` while the runtime produces them. Keep `await`, `yield`, channel operations, task and isolate failure rules in core. Package errors already have ordinary declarations. Preserve the checked single-throw error adapter and caller location. |
| [Catalog](../../../compiler/src/standard_packages.h), [graph](../../../driver/common/package_graph.c), [graph storage](../../../driver/common/package_build_internal.h), [native order](../../../driver/common/package_native.c) | Six public entries and revision 30 are compiled in. Fixed arrays and traversal depend on the count. Use an explicit distribution index for public names and canonical paths. Keep `textcase` private. Scanning all directories would expose private packages. Preserve isolation, containment, collision checks, declared dependencies and lockfile behavior. |
| [Snapshot generator](../../../scripts/embed_basic.py) and [distribution builder](../../../scripts/build.py) | The generated header contains Meo source and native includes. It is a copy with a defined purpose. Generate it from the same package declarations as the installed build. Remove hand-coded text tables from the generator. Keep resolver-free hosts, scoped resolvers and CLI builds distinct. Never silently replace an invalid installed provider with the snapshot. |
| [Feature flags](../../../compiler/include/compiler.h) and [Windows driver](../../../driver/toolchain/clang_windows.c) | Keep flag values stable. Filesystem and process gates affect imports, the child flag defines `MEO_NO_CHILDREN`, and the filesystem callable flag has no consumer in the reviewed code. Characterize it before changing it. Windows executable paths request `-lws2_32` even without a proven network dependency. Audit system library selection separately from actual linked size. [socket_pilot.h](../../../runtime/concurrency/socket_pilot.h) serves a probe guarded by `MEO_SOCKET_PROBE`. |

## Architecture choice

| Option | What it buys | Limitation |
| --- | --- | --- |
| Generate the current C table from stdlib | Low risk first comparison. One maintained declaration per method. | A new method still needs a compiler rebuild. Useful only as a transition. |
| Require explicit free functions | Existing type checks and ordinary dispatch. | Breaks existing callers and can add copies at the Meo call boundary. |
| Add unrestricted extensions immediately | Third parties can offer receiver syntax. | Requires scope, ambiguity, priority, nullable access and effect rules. It leaves the C borrow and output problem open. |
| **Use package declarations with a small, versioned set of default bindings** | The installed compiler can discover methods. Existing call sites work without importing the whole module. Both ordinary functions and bounded native operations can participate. | Requires a declaration reader, validation, fallback generation and compatibility tests. |

The last option is the recommended target. [Rust's prelude](https://doc.rust-lang.org/reference/names/preludes.html)
illustrates lookup of implicit names without declaring them in every module.
[Kotlin extensions](https://kotlinlang.org/docs/extensions.html) illustrate
static receiver selection. [Dart's conflict rules](https://dart.dev/language/extension-methods)
show the import and qualification choices that public extensions introduce.
Meo can adopt the narrower pieces independently.

### Proposed binding contract

1. A standard distribution index identifies the default declaration sets.
   Use package-owned typed declarations as the source of truth. A manifest
   may locate them. Avoid duplicating Meo signatures in TOML, C and Meo.
   Reuse the existing type parser and argument binder. An ordinary package
   can offer the same calling mechanism through explicit imports. Only the
   distribution supplies implicit scope.
2. Resolve real members and language primitives first. Use static receiver
   types for package candidates. Preserve V1 positional, non-generic, non-null
   string calls. Reject ambiguous candidates with both locations. Keep
   ordinary qualified calls available. No unrelated import may override
   an existing operation or grant unsafe access.
3. Resolve once per concrete specialization. Retain receiver, argument and
   result types, target identity, call site, borrow requirements and effects.
   Use the same result in type hints, specialization, exception flow, resource
   analysis, suspension, reachability and C emission. Derive effects from the
   checked target or a verified primitive contract. A manifest cannot certify
   an arbitrary function as pure, safe or non-suspending.
4. Separate declaration availability from live code. Existing no-import
   methods in dead bodies must still type-check without the installed library.
   Generate a compact V1 compatibility signature set for that case. Validate
   installed definitions against it when used. New declarations come from
   the installed package. Retain the full snapshot for resolver-free C hosts.
   A selected installed implementation that fails to load is a build error.
5. Lower ordinary targets through normal calls. For native fast paths provide
   bounded, counted UTF-8 inputs and a tracked output sink. The existing
   [extern parser](../../../compiler/src/frontend/parser_external.c) accepts
   `cstring` and string array views. A single [cstring](../../../runtime/memory/string_runtime.h)
   rejects embedded zero bytes and materializes storage. It cannot substitute
   for the counted span. Keep borrows synchronous, prevent retention, evaluate
   arguments once, and track output and scratch before failure. Keep the
   service internal while inline providers depend on it. Separately linked
   providers require an explicit lifetime and calling convention contract.
6. Select helpers by provider identity and reachable target. Preserve
   independent native units, shared cleanup, macro rules and dependency
   order. Resolve private dependencies through the package graph. Changing
   whether a missing declared dependency is tolerated would be a separate
   packaging decision. Removing the compiler's knowledge of `textcase` alone
   does not make that directory optional.

## Implementation order and exit criteria

Rows 1–10 correspond to milestones 9.1–9.10. Each should be independently reversible.
Keep the previous compiler and its matching installation for comparisons.
Separate an internal refactor from the first change in accepted source.

| Step | Work | Evidence needed before proceeding |
| --- | --- | --- |
| 1. Freeze the behavior | Extend the independent [50-method matrix](../../../tests/fixtures/string_method_tests.py) with the eight newer names exercised by [Unicode extensions](../../../tests/fixtures/unicode_extensions.meo). Record successful, rejected and omitted cases for all 58. Add same-name, alias, callback and dead-body cases. | Check each method alone, invalid arity and result inference, source location and preservation of prior output. Capture the allocation and dependency baselines above. |
| 2. Share resolution | Introduce a resolved operation for string calls backed initially by the existing table. Have all its consumers use it. Keep discovery free of evaluated-call effects. | Byte-identical C for unchanged lowering, same diagnostics, reachable helpers, catch paths and allocation counts. Verify compiler allocation failure and reset between builds. |
| 3. Prove the package path | Supply a minimal typed declaration set for `contains`. Reuse its existing C algorithm and counted span. Load the declaration at build time and generate the V1 fallback from it. Add an ordinary function binding as a control. | With one unchanged executable, add a second receiver spelling in a disposable package, call it, change its implementation, restore it, and prove an unrelated package cannot capture it. Test an embedded zero, temporaries, missing helpers, invalid signatures and unused code. Remove the original semantic row and per-operation C name. |
| 4. Prove an owned result | Migrate `trim` and alias `trimSpace` using the tracked output sink. Exercise chains and throwing arguments. | Same results, allocation behavior, cleanup and evaluation order with single and persistent failures. Stop bulk migration if a wrapper adds copies, exposes a borrowed result or widens exception paths. |
| 5. Finish text in batches | Move the other searches and transformations, then parsing, then scalar formatting and interpolation, then casing and normalization. Route private dependencies through the common selector. | All 57 package-backed spellings now come from package declarations. Preserve `conversion_parse_noalloc`, `string_method_contract`, `unicode_temporary_cleanup`, Unicode conformance, strict error sites and nullable results. Delete dedicated provider flags, loader and C symbol branches when their final consumers, including join, are gone. |
| 6. Remove conversion name scans | Resolve the native error service from typed operations. Preserve the implicit compatibility path, explicit import precedence and exception identity. Keep low-level partial transfers and unsafe pointer checks distinct. | Same-named user functions create no native dependency. Cover transitive imports, weak resources, closed handles, invalid offsets, partial writes, split UTF-8, late completion and failed allocation. Run the native ownership and alias suites. |
| 7. Finish collection policy | Bind string list join through the text path. Evaluate value searches with [collection_cost.py](../../../tests/harness/collection_cost.py). Move only operations whose weak, complexity and rollback guarantees survive. | Run `list_join`, `list_identity_search`, `weak_expiration_nested_iteration`, `embedded_set_algebra_iteration_fault`, `iterator_guard_*` and `cursor_pair*`. A negative decision with measured reasons is valid for a storage primitive. |
| 8. Complete distribution separation | Generalize the small index from step 3 to all providers. Replace fixed graph slots and snapshot special cases. Retain exact revision matching until a different compatibility policy is separately proven. | Add a public test package without rebuilding the installed compiler. A private sibling remains inaccessible. Test both import spellings, same-name locals, bad roots, wrong revisions, cycles, platform gates, custom resolvers and snapshot parity. |
| 9. Narrow host dependencies | Specify the existing host services, test Windows system library selection and try a non-network readiness provider whose factory takes a different argument shape. Extend only the shared contracts shown to be missing. | Check ordinary package substitution, unsupported targets, executable and library builds, `tcp_flow`, `async_provider`, `async_capacity`, `async_stream`, `async_child`, `async_console` and `retained_callback`. Retain charges and storage through final acknowledgement. |
| 10. Delete superseded paths | Remove obsolete string tables, package-specific code generation, duplicate loaders, dead compatibility branches and stale documentation. Record each retained intrinsic with its guarantee and tests. | Repeat the [V1 matrix](v1-library-baseline.md), frozen clients, examples, rejections, generics, runtime validation, fault injection, sanitizer and leak checks on supported hosts. Record emission time, C bytes, compile/link time and executable size separately. |

Steps 6 and 8 can proceed after the two pilots. Step 7 needs the owned
result path. Step 9 can proceed independently of the string migration.
Defer linked text providers, public extension syntax and a looser revision
policy until each has a use case and a compatibility decision. If an
incompatible distribution change is necessary, update all manifests and the
compiler together, regenerate the snapshot and retain the previous matched
pair for rollback. Keep the [limitation IDs](../../history/urgent-refactor-limitations.md#limitations-after-8610)
stable, especially L5–L8, and record verification when behavior changes.

### Completion test

Give a library maintainer the installed compiler and a disposable stdlib.
They should be able to add a counted string query, a string transformation
and a new ordinary public package, run unchanged V1 callers, and replace and
restore implementations without touching compiler sources. Check the
opposite direction too. An empty program and one using only core storage
must still emit without a library. Every retained named exception to this
rule should identify the language guarantee that requires it.
