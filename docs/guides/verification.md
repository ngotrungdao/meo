# Phase 11.18 — Consolidate verification

> **Status:** current · **Authority:** verification procedure · **Owner:** verification

> **Historical revision record.** Current installation and build commands are in the [installation guide](installation.md). The commands, paths, versions and sizes below are evidence for this revision, not current setup instructions.

**Status — complete.**

## Meo author verification

Use separate binaries and preserve both fingerprints. The
[comparison guide](../../tools/bind/meo/README.md) lists the required
reference inputs. Run the following against a private installation.
Use the platform executable suffix on Windows.

```text
python -B tests/harness/native_bind_tests.py --compiler <install>/meo --inputs dist
python -B tests/harness/native_bind_matrix.py --compiler <install>/meo --inputs dist --output <scratch>/matrix
python -B tests/harness/phase21_scratch.py --compiler <install>/meo --probe <scratch>/matrix/tracked_release --inputs dist
python -B tests/harness/phase21_distribution.py --compiler <install>/meo --reference <previous>/meo-bind --inputs dist
```

The matrix builds a separate allocation-tracked executable. Pass
`--reference <previous>/meo-bind` for the corresponding C++ matrix.
On Linux and macOS run `tests/harness/phase21_rules.py` with `--compiler`,
`--reference`, `--candidate` and `--sanitize`. macOS does not run LeakSanitizer.
The default instrumented author checks runtime invariants. Report a
supplementary `--release-probe` run separately. It retains allocation
tracking and output comparisons while omitting per-operation invariant
checks.
The distribution rehearsal uses private copies. It verifies the author
pin, runs the extracted commands and restores use of the original reviews,
project pin and consumer with their original compiler and author.

## Published test inventory

`tests/test_inventory.json` is the machine-readable inventory of the main
verification suites. Each entry records its subsystem, governing rules,
targets, prerequisites, cost, tier, expected result and command.

The tiers keep the fast feedback path separate from expensive proof:

- **quick** — architecture, generated-header freshness, embedded snapshot,
  default bindings, distribution manifest, external declarations and
  negative controls; expected in seconds or a few minutes.
- **standard** — compiler context, source ranges, diagnostics and analysis
  isolation probes.
- **engine** — debugger protocol, stepping, evaluation, ownership, exceptions,
  tasks and Test Explorer with a working native LLDB DAP.
- **editor** — installed LSP and debugger suites with a VSIX, desktop VS Code
  and LLDB DAP. See the [installed workflow](installation.md#tests).
- **hardware** — bounded framework checks. The Mac test requires a real
  Metal device and an available AppKit session. Windows and WSL run CPU
  controls only. Visible interaction and stress workloads are separate.
- **desktop** — focused AppKit project with injected input. Run only
  on an unlocked test Mac with an active graphical login.
- **candidate** — extracted compiler, project shutdown, reuse, archives,
  converted bitcode and both original and generated Apple adapters.
  The Mac run needs Xcode, the LLDB adapter and a Metal device.
- **matrix** — package, diagnostics, native flow and distribution contracts.
- **fault** — every-allocation-site sweeps such as CLI status and class copy.
- **scale** — large generic/acceptance matrices.
- **platform** — Linux, macOS and Android-specific driver and native suites.

Fault sweeps, scale matrices and platform/toolchain audits are never part of
the quick tier. The inventory records their prerequisites explicitly so a
missing NDK, KVM, Clang, reference compiler or platform host is visible
before a test starts.

## Lightweight development suite

`tests/harness/run_quick.py` defaults to `tier: quick` entries and runs them in
repository order. It resolves Python, compiler, C compiler, installation,
stdlib and dist paths for the inventory commands. It can list the tier with
`--list` and accepts alternate `--compiler`, `--cc` and `--evidence` paths.

Use `--tier engine` with `meo debug --adapter-path` configured, or
`--tier editor --code <cli> --vsix <package>` for a native desktop run.
Use `check_release_candidate.py` for a fresh installation and rollback checks.

The quick tier currently contains:

- dependency architecture and its embedded negative controls;
- project commands, check and test discovery;
- LSP framing, diagnostics, navigation, search, rename, completion, signature help,
  snapshot reuse and cancellation;
- debugger source maps and VS Code extension assets;
- readable-runtime and embedded-snapshot freshness;
- standard default-binding catalog;
- versioned distribution manifest;
- external declaration compatibility;
- [native transfer boundaries](../../tests/harness/phase28c.py) in a CLI
  project, including nested callables, release counts and build rollback;
- non-network async runtime smoke (tasks, channels, atomics, async operations and backends);
- intentional-leak and failed-build output-preservation negative controls.

The [struct migration harness](../../tests/harness/struct_data_tests.py)
checks the source-language boundary through a CLI project. Run it with
`python -B tests/harness/struct_data_tests.py --compiler <install>/meo`.
Use the platform executable suffix on Windows.

The [async smoke](../../tests/harness/async_smoke_tests.py) creates and
runs a CLI project with a local dependency and checks suspension diagnostics
and rollback. It also compiles and executes each selected allocation probe,
checks exit status and output, and runs targeted lifecycle controls before
skipping the fault sweeps. See the [concurrency audit](concurrency-audit.md)
for the coverage boundary and the [Phase 28 guide](phase-28.md) for the
separate project, scheduler and socket ownership checks. The full counted allocation audit
(`tests/harness/run_runtime_cases.py --async-audit`) and sanitizer lanes remain
longer regression checks outside the quick tier.

For the [unsafe transfer rule](../language/syntax.md#explicit-resource-transfers),
use a compiler with revision 70 of the standard library. The CLI test checks
the same invalid programs through `meo check`, `meo build` and `--emit-c`.
It runs the previous executable after rejection and rebuilds the repaired
source. The [owner tests](../../tests/fixtures/native_owner_returns_tests.py)
exercise allocation failures during typed returns and field replacement.
The [native transfer suite](../../tests/fixtures/native_transfer_tests.py)
also runs the owned-output and factory cases.

The [permanent native field project](../../tests/harness/phase28d.py) checks
that the standard packages contain no transfer expressions. It builds and
runs in both profiles, checks release counts, closes and reopens a resource
while a worker is active, and verifies that rejected builds preserve the
executable. To include the tracked runtime and allocation failure probes, run

```sh
python -B tests/harness/phase28d.py --compiler dist/meo.exe
```

Run the [Phase 30 regression suite](../../tests/harness/phase30_12.py)
on one host at a time after the quick tier. Use the installed compiler,
matching standard library and `meo-bind`. The suite creates temporary CLI
projects and compares the first source diagnostic across `check`, `build`
and `build --debug`. It checks both executables after every rejection,
runs them again and exercises allocation failure, cancellation, worker
retirement, records, final values, rejection fixtures and installed packages.
The 30.4 project includes the 30.11 ownership checks. Use `--only 30.7`
to repeat the offline session check alone.

On Linux, follow the [installation guide](installation.md#wsl--linux-x64)
to stage and verify the bundled toolchain beside the compiler. The installed
package inspection test uses `meo-bind inspect`, which looks for
`llvm/bin/clang` in that installation. Setting `MEO_CLANG` for a source
build alone leaves that path missing.

```sh
python -B tests/harness/phase30_12.py --compiler dist/meo.exe
```

Run the [Phase 33 nullable suite](../../tests/harness/phase33.py) with
`python -B tests/harness/phase33.py --compiler dist/meo.exe`. It exercises
the [nullable cases](../../tests/fixtures/phase33.json) in both profiles,
checks rollback and repeats allocation failures with retry. The quick tier
uses `--only quick`. Use `--only projects` or `--only allocations` to isolate
a failure. The `--only baseline` mode requires a pre-Phase 33 installation.
Run Windows x64 first and then the corresponding Linux commands in WSL.

Run the [Phase 32 conformance suite](../../tests/harness/phase32.py) with
`python -B tests/harness/phase32.py --compiler dist/meo.exe`. It checks the
[case catalogue](../../phase%2032.md#case-catalogue), additional controls,
both build profiles, rejection rollback and allocation failures. The quick
tier runs `--only quick`. Run the full suite with the installed compiler on
Windows x64 and then WSL Linux x64. Use the matching Linux executable there.

Run the [Phase 31 ownership suite](../../tests/harness/phase31.py) on the
same host before moving to the next platform. It uses local providers
and runs six groups sequentially. To repeat a group, add `--only` and
one or more of `buffers`, `workers`, `lifetimes`, `atomic`, `channels` or
`runtime`. The runtime group checks 19 fixtures in smoke mode. The other
groups check rollback, native accounting and allocation failures. The
Phase 30 suite supplies the full scoped-buffer allocation sweep.

```sh
python -B tests/harness/phase31.py --compiler dist/meo.exe
```

The [session cancellation project](../../tests/harness/phase30_7.py)
runs the TLS session source with a gated test provider. It holds a worker
across reconnect and checks release order with normal and zero cleanup
budgets. The default command uses no network.

```sh
python -B tests/harness/phase30_7.py --compiler dist/meo.exe
```

On WSL Linux, use the installed Linux compiler path. Only with explicit
live TCP approval, append `--wsl-loopback` for a separate check with the
installed TLS provider, a temporary localhost certificate and a server
bound to IPv4 loopback. It requires OpenSSL and Clang sanitizer runtimes.

## Negative controls and retained evidence

`tests/harness/check_negative_controls.py` verifies that the allocator probe
explicitly reports an intentional 7-byte live allocation and exits with its
dedicated failure status. It also runs a rejected compile against a
pre-existing output and requires the output bytes to stay unchanged while the
first language diagnostic is reported.

Dependency-check negative controls remain in
`tests/harness/check_architecture.py`: it injects forbidden and unapproved
edges, an obsolete exception and stale artifacts, and requires each to fail
for the intended reason.

The quick runner stops at the first failing command and retains a JSON record
containing the entry ID, command, return code, stdout, stderr and expected
result at `<evidence>/first-failure.log` (default under the system temporary
directory in `meo-test-evidence`). It does not delete the failing output
evidence. This was exercised during development: a missing embedded-file
path and a missing unwind runtime both left the full first-failure record.

## Helper consolidation

Existing shared `run_command`/`build_windows_executable` helpers remain in
`tests/fixtures/test_support.py`. No broad helper merge was made: Windows
clang config loading, target flags and failure output differ across hosts,
and merging those paths without preserving the differences would hide the
first failure. The new negative-control runner instead passes explicit
Windows target/sysroot/runtime flags and keeps its platform branch visible.

## Verification

`python tests/harness/run_quick.py --compiler dist/meo.exe --cc
dist/llvm/bin/clang.exe` passed all quick entries:

- architecture: 258 inputs, 5,171 dependencies, 666 policy entries;
- runtime fragments fresh;
- embedded snapshot fresh;
- default bindings canonical;
- distribution manifest verified, stdlib revision 49;
- external declarations 61 cases plus module checks;
- intentional leak detected;
- failed build preserved prior output and reported the first error.

## Source formatting contract

`meo fmt file.meo` prints a preview. `meo fmt --check file.meo` returns
0 for formatted input and 1 for differences or errors. `meo fmt --write file.meo`
replaces one changed file through a sibling temporary file. Usage errors
return 2. The source must pass compiler analysis before and after formatting
in its project module or as a standalone file. A failed check or publication
leaves the original in place.

The first formatter normalizes leading indentation to four spaces per
brace level and removes horizontal padding at code line ends. It keeps
token spellings and order, comments, directive lines, quoted literals,
template contents including interpolation, UTF-8 bytes, individual LF
and CRLF endings and the presence or absence of a final newline. Lines
starting inside a block comment or multiline literal are preserved.
The editor requests the same transformation for the current document.

## Test Explorer

Run `python tests/harness/debug_test_explorer_tests.py --compiler dist/meo.exe`
and `python tests/harness/check_meo_extension_host.py --compiler dist/meo.exe`
sequentially, substituting the native compiler path on each platform. The
first harness accepts `--lldb-dap` and the second accepts `--code`. Both
create application projects. The first checks selection, interrupted runners
and breakpoints in test and application code. The second installs the VSIX
in an isolated profile, opens the project folder, runs the registered test
profiles and checks discovery updates. See the [CLI contract](testing.md).

## Live task inspection

Run `python tests/harness/debug_tasks_tests.py --compiler dist/meo.exe`
with the native compiler and optionally `--lldb-dap`. The probe creates a
CLI package and uses the scheduler's heap accounting. It compares normal
execution, source stops with inspection enabled and disabled, and detach
while a worker waits on a local channel. A shutdown receipt requires
ordered cleanup and zero remaining heap bytes. A separate isolate run
checks an atomic stop, proxy isolation and retirement. Add `--profile` for
a first-inspection time and task memory reads. Use `--compare` with an
original 13.14 compiler to compare the same requests, including the
formerly truncated recursive stack.

Run `python tests/harness/debug_task_pages_tests.py --compiler dist/meo.exe`
to inspect 17 tasks, 36 frames, 131 fields, a cycle, nested lists, maps,
sets, captured values and UTF-8 continuations. The project replaces a
weak target between stops and checks weak collection removal, expired
closures, stale references and native resource state. Its exit check
requires the exact release order and zero tracked isolate and process
heap bytes. The installed extension-host test expands a parked map pair,
scalar and strong and weak object fields in **Meo tasks**.
`debug_map_tests.py` checks graph bounds, index growth and rollback,
partial and corrupt reads, interrupted responses, allocation failure
and adapter cleanup without an engine.

## Ownership debugger profile

Run `python tests/harness/debug_ownership_tests.py --compiler dist/meo.exe`
with the matching native compiler path on each host. Use `--lldb-dap` for a
non-default adapter. This creates a CLI project and compares inspection off
and on across five stops. One stop asks only for counts and a scalar.
The other four start with Watch, Variables or hover and repeat lookups.
The harness sets `MEO_DEBUG_OWNERSHIP_PROFILE=1` to report per-request
ownership memory reads, requested bytes, records, cache hits and cache
storage on debugger stderr. The locals counters report the native Locals
array size and the number of directly mapped entries before adding synthetic
rows or recovering exception storage. The profile omits raw window bytes
and addresses.
Counts exclude other LLDB traffic. Stack and inspection timings measure
client-observed wall time separately and exclude build and launch. Compare
counts and cleanup invariants first. Timing varies with host activity.

For matched measurements, save the previous compiler alongside its
toolchain before rebuilding. Add `--compare dist/meo-1311b.exe --timings`
to the command above, substituting the saved path on each host. Use the
same LLDB adapter for both versions. After the inspection-off control the
harness runs three pairs in alternating order. It reports the median
of each request and the median of each per-run total. Variables time is
included in inspection. The combined total adds stack and inspection
within each run. The regression checks the visibility of all 34 pairs
of strong and weak bindings and bounds the number of extra native locals
in this fixture. It imposes no wall-time threshold.
