# Phase 10.9 readiness migration

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

## 10.9.1 Readers and writers

| Input or consumer | Responsibility |
| --- | --- |
| [std.net](../../../stdlib/net/src/net/ready.meo) | Sole shipped readiness declaration. The [manifest](../../../stdlib/net/meo.toml) orders native inputs. |
| [Package reader](../../../driver/common/package_manifest.c) | Read optional V1 native.readiness with an inline source or sources. [Graph lookup](../../../driver/common/package_graph.c) restricts it to the owning entry module. |
| [Direct driver](../../../driver/common/source_build.c) and [package driver](../../../driver/common/package_compile.c) | Supply the same build-scoped metadata callback, including locked builds. No generated lockfile declaration. |
| [Module loader](../../../compiler/src/core/compiler_modules.c) | Discover source blocks before parsing callers. Both inputs feed parse_readiness and the same ReadyOp list. The [parser](../../../compiler/src/frontend/parser.c) skips the already checked block. |
| [Embedding generator](../../../scripts/embed_basic.py) | Emit module units and target includes. Generate legacy lookup data only for a distribution containing a legacy declaration. Resolver-free hosts use the generated snapshot. |
| [Signal fixtures](../../../tests/harness/check_ready_factory.py), [TCP control](../../../tests/fixtures/net_legacy.toml) and [renamed packages](../../../tests/fixtures/package_independence_tests.py) | Deliberately retain V1 writers. The design experiment and phase10_baseline use the Signal staging helper. The [TCP comparison](../../../tests/harness/check_net_source.py) swaps forms in a disposable installation. |

## 10.9.2 Migrating a package

Move the contents of the manifest string unchanged into one module-level
`extern "C" readiness { ... }` block in the entry module. Remove the
manifest key in the same change. Keep the provider, owner names, private
symbols, operation order and [error adapter](../../language/native-packages.md#package-error-adapters-r4).
Keep native.source or native.sources, select rules, target substitutions,
units, headers, libraries, linked symbols and dependency edges in the manifest.

| Unchanged clause | Caller and effect |
| --- | --- |
| open O f step | f(string, int64) directly initializes O |
| openWait O f step | Same arguments with optional final int64 timeout, may suspend |
| open O f(T...) step | Exactly the declared positional arguments, including zero for f() |
| openWait O f(T...) step | Declared arguments followed by optional timeout, may suspend |
| derive O f R step | O.f([timeout]) directly initializes independent R, may suspend |
| query O f step | O.f() returns int64 synchronously |
| close O f | O.f() returns void and uses shared release |
| read O f step | Writable NativeBuffer, offset, length and optional timeout, returns int64 and may suspend |
| write O f step | Same with read-only input, returns int64 and may suspend |

T is int64, bool or string. Omitting parentheses preserves the original
string and number fields. Empty parentheses select a typed zero-argument
factory. Keep borrowed strings valid only during the step. See the
[typed example](../../../tests/fixtures/ready_source.meo).

## 10.9.3 Compatibility and errors

An older compiler without 10.5 source support needs the manifest form.
For an ordinary package supporting both generations retain the V1 form
and only use shapes the oldest compiler understands. A new compiler can
load different modules using different forms together. Never declare
both in one module. The duplicate provider diagnostic identifies the
second declaration and the first origin. Repeated source blocks fail too.
Identical providers in separate modules may share an implementation and
the union of reachable callbacks. Conflicting implementations under one
provider symbol fail. Use separate C namespaces for independent providers.

Keep revision 49. The source syntax, native ABI and distributed package
contract are unchanged. Regenerate the private snapshot after changing
the generator. Roll back with the 10.8 compiler and its matching library.
Do not mix generated private headers between compiler trees.

## 10.9.4–10.9.5 Compiler and distribution

[Method resolution](../../../compiler/src/sema/sema_expressions.c) carries
the selected operation into [lowering](../../../compiler/src/lowering/emit_c_builtin_receiver.c).
Direct derived initializers retain the factory diagnostic. A single
ready_waits predicate supplies the effect for all shapes. Evaluate
arguments once, then record the effect, check the timeout and emit one
creation call. The operation pointer is borrowed from the compiler arena.
No runtime owner, allocation or thread was added.

Removed the per-provider readiness field and empty snapshot slots.
The compatibility callback, typed factory discriminator, source spans,
runtime feature selection and [public masks](../../../compiler/include/compiler.h)
have distinct consumers or compatibility obligations. No obsolete
readiness feature flag was found. No change to target selection,
cleanup roots or packaging layout was needed.

## 10.9.6 Reproduction

Build with scripts/build.py under tiny/phase10/10.9-final/windows and
linux, or ~/meo-baselines/10.9-final/install on macOS. Use matching
--compiler and --cc paths for these checks.

- [check_ready_boundary.py](../../../tests/harness/check_ready_boundary.py)
  with --cc compares fresh snapshot bytes, checks the shipped API against
  the frozen contract and compiles a temporary manifest-only snapshot.
  Six negative controls cover a TCP method, a new TCP callback, an extern
  from another host package, legacy metadata, hidden public metadata and
  a changed declaration. This lexical audit excludes the generated header
  and permits common names such as close. It complements execution tests.
- Run run_phase9_compiler_probe.py --run-generated with --cc, then repeat
  with --positive tests/fixtures/modules/net_identity/main.meo and --winsock.
  Run check_ready_factory.py and check_net_source.py for declaration parity,
  callback omission, diagnostics and preserved C. Run package_independence_tests.py
  for locked mixed packages, conflicts, restoration and unchanged outputs.
- Follow the [memory gate](phase-10-readiness-implementation.md#1055-hard-memory-gate)
  and [TCP reuse procedure](phase-10-tcp-native.md). Run the TCP async
  audits, rejection suite and phase10_baseline.py followed by --audit-saved.
  On POSIX enable ASan and UBSan, WSL leak detection and separate macOS
  leaks runs. On Windows use allocation and handle accounting.

## Revision 49 verification

The three fresh builds passed the six audit controls, generated snapshot
comparison and temporary legacy snapshot build. All nine TCP comparisons
passed per host, including the unknown method initializer diagnostic.
The resolver-free probes covered 2 diagnostic, 20 ordinary and 69 TCP
allocation failure sites. Repeat the embedded TCP command with
tests/fixtures/modules/tcp_listener/main.meo and require meoNetListen,
meoNetPort, meoNetRelease, meo_tcp_register, meo_tcp_unregister and meo_tcp_drain.
The listener omitted meoNetConnect, meoNetAccept, meoNetRead, meoNetWrite and
meoNetTransfer on each host. Windows windows_link_selection.py --trace-links
also passed the Winsock request and PE import comparisons.

Each host rejected the intentional leak. Each readiness form passed 100
single and 100 persistent fault positions. The one-round stress test passed
49 of each. The 32-round test required 225 acquisitions and releases and
160 arms and disarms with no outstanding tracked resources. The revision
47 comparison joined 256 sockets per candidate, reusing 233 on Windows
and 253 each on WSL and macOS.

Windows compiler and package cleanup held 51 handles across 1,099 injected
failures. Revision mismatch held 45 across 196. These are stable process
counts. Windows coverage uses ledgers and handles. WSL used ASan with
leak detection and UBSan. macOS used ASan and UBSan with separate leaks
checks. Both POSIX hosts passed the C and C++ export sanitizer suite.
ASan has limited support for makecontext and swapcontext. The explicit
lifetime checks remain necessary.

All hosts passed 772 rejection checks, locked and renamed package tests,
mixed providers and output preservation. The table records fault positions
per mode, once for single failure and again for persistent failure. Counts
are observations from this run and can vary with scheduling.

| Host | tcp | tcp_async | tcp_flow | Saved TCP |
| --- | ---: | ---: | ---: | ---: |
| Windows | 94 | 122 | 189 | 189 |
| Linux WSL | 94 | 122 | 194 | 194 |
| macOS | 96 | 121 | 238 | 267 |

The other saved programs passed 9 console, 4 Unicode and 100 Signal
positions per mode on each host. No tracked leak or duplicate release
was observed. Logs are under tiny/phase10/10.9-final with host suffixes
0 for Windows, 1 for WSL and 2 for macOS.
