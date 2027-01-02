# Verification tiers and test inventory

> **Status:** current · **Authority:** implementation · **Owner:** compiler team

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Replay ownership and delivery proofs under the new value contract. Distinguish changed expected rejections from unrelated diagnostic drift. The earlier examples below describe the Phase 47 baseline.

Start with the [lightweight suite](#lightweight-development-suite).
Run Windows x64 and WSL Linux x64 sequentially. Preserve package locking,
stop on an alarm and keep the first failing log. Stress tests, live TCP
and the 10.10 rerun require a separate request.

## Published test inventory

Use the [test placement guide](../../tests/README.md#where-to-add-a-regression)
to find the suite, data and command for a feature. Run `python -B tests/run.py --list` for commands,
topics and prerequisites. Topic execution defaults to quick. Use `--id` to select a single registered command.

`tests/test_inventory.json` is the machine-readable inventory of the main
verification suites. Each entry records its subsystem, governing rules,
targets, prerequisites, cost, tier, expected result and command.

The tiers keep the fast feedback path separate from expensive proof:

- **quick** — architecture, generated-header freshness, embedded snapshot,
  default bindings, distribution manifest, external declarations and
  negative controls; expected in seconds or a few minutes.
- **standard** — compiler context, source ranges, diagnostics and analysis
  isolation probes.
- **manual** — select an individual command ID after checking its
  prerequisites. Historical comparisons require their specified compiler.
  See [explicit selections](../../tests/README.md#explicit-selections)
  for restricted workloads.
- **engine** — debugger protocol, stepping, evaluation, ownership, exceptions,
  tasks and Test Explorer with a working native LLDB DAP.
- **editor** — installed LSP and debugger suites with a VSIX, desktop VS Code
  and LLDB DAP. See the [installed workflow](#tests).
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

`tests/run.py` defaults to `tier: quick` entries and runs them in
repository order. It resolves Python, compiler, C compiler, installation,
stdlib and dist paths for the inventory commands. List only that tier with
`quick --list` or supply alternate `--compiler`, `--cc` and `--evidence` paths.

Use `--tier engine` with `meo debug --adapter-path` configured, or
`--tier editor --code <cli> --vsix <package>` for a native desktop run.
Use `check_release_candidate.py` for a fresh installation and rollback checks.

Run from the checkout. On Unix substitute the installed compiler and host Clang.

```text
python -B tests/run.py --compiler dist/meo.exe --cc dist/llvm/bin/clang.exe
```

The quick tier currently contains:

- [handbook controls and example projects](documentation.md#verify-examples)
- dependency architecture and its embedded negative controls;
- project commands, check and test discovery;
- LSP framing, diagnostics, navigation, search, rename, completion, signature help,
  snapshot reuse and cancellation;
- debugger source maps and VS Code extension assets;
- readable-runtime and embedded-snapshot freshness;
- standard default-binding catalog;
- versioned distribution manifest;
- external declaration compatibility;
- [native transfer boundaries](../../tests/interop/resources/transfer.py) in a CLI
  project, including nested callables, release counts and build rollback;
- non-network async runtime smoke (tasks, channels, atomics, async operations and backends);
- intentional-leak and failed-build output-preservation negative controls.

The [struct migration harness](../../tests/language/records/struct_data_tests.py)
checks the source-language boundary through a CLI project. Run it with
`python -B tests/language/records/struct_data_tests.py --compiler <install>/meo`.
Use the platform executable suffix on Windows.

The [async smoke](../../tests/concurrency/tasks/async_smoke_tests.py) creates and
runs a CLI project with a local dependency and checks suspension diagnostics
and rollback. It also compiles and executes each selected allocation probe,
checks exit status and output, and runs targeted lifecycle controls before
skipping the fault sweeps. See the [concurrency audit](../guides/concurrency.md)
for the coverage boundary and the [async reference](../concurrency/async.md) for the
separate project, scheduler and socket ownership checks. The full counted allocation audit
(`tests/runtime/cases/run_runtime_cases.py --async-audit`) and sanitizer lanes remain
longer regression checks outside the quick tier.

For the [unsafe transfer rule](../interop/native-resources.md#explicit-resource-transfers),
use a compiler with revision 74 of the standard library. The CLI test checks
the same invalid programs through `meo check`, `meo build` and `--emit-c`.
It runs the previous executable after rejection and rebuilds the repaired
source. The [owner tests](../../tests/interop/providers/native_owner_returns_tests.py)
exercise allocation failures during typed returns and field replacement.
The [native transfer suite](../../tests/interop/resources/native_transfer_tests.py)
also runs the owned-output and factory cases.

The [permanent native field project](../../tests/interop/resources/permanent_fields.py) checks
that the standard packages contain no transfer expressions. It builds and
runs in both profiles, checks release counts, closes and reopens a resource
while a worker is active, and verifies that rejected builds preserve the
executable. To include the tracked runtime and allocation failure probes, run

```sh
python -B tests/interop/resources/permanent_fields.py --compiler dist/meo.exe
```

Run the [Phase 30 regression suite](../../tests/memory/allocations/offline_contracts.py)
on one host at a time after the quick tier. Use the installed compiler,
matching standard library and `meo-bind`. The suite creates temporary CLI
projects and compares the first source diagnostic across `check`, `build`
and `build --debug`. It checks both executables after every rejection,
runs them again and exercises allocation failure, cancellation, worker
retirement, records, final values, rejection fixtures and installed packages.
The 30.4 project includes the 30.11 ownership checks. Use `--only 30.7`
to repeat the offline session check alone.

On Linux, follow the [installation guide](../getting-started/installation.md#wsl--linux-x64)
to stage and verify the bundled toolchain beside the compiler. The installed
package inspection test uses `meo-bind inspect`, which looks for
`llvm/bin/clang` in that installation. Setting `MEO_CLANG` for a source
build alone leaves that path missing.

```sh
python -B tests/memory/allocations/offline_contracts.py --compiler dist/meo.exe
```

Run the [Phase 33 nullable suite](../../tests/language/nullable/promotion.py) with
`python -B tests/language/nullable/promotion.py --compiler dist/meo.exe`. It exercises
the [nullable cases](../../tests/language/nullable/promotion.json) in both profiles,
checks rollback and repeats allocation failures with retry. The quick tier
uses `--only quick`. Use `--only projects` or `--only allocations` to isolate
a failure. The `--only baseline` mode requires a pre-Phase 33 installation.
Run Windows x64 first and then the corresponding Linux commands in WSL.

Run the [Phase 32 conformance suite](../../tests/language/semantic_rules.py) with
`python -B tests/language/semantic_rules.py --compiler dist/meo.exe`. It checks the
case catalogue, additional controls,
both build profiles, rejection rollback and allocation failures. The quick
tier runs `--only quick`. Run the full suite with the installed compiler on
Windows x64 and then WSL Linux x64. Use the matching Linux executable there.

Run the [Phase 31 ownership suite](../../tests/memory/ownership/ownership_audit.py) on the
same host before moving to the next platform. It uses local providers
and runs six groups sequentially. To repeat a group, add `--only` and
one or more of `buffers`, `workers`, `lifetimes`, `atomic`, `channels` or
`runtime`. The runtime group checks 19 fixtures in smoke mode. The other
groups check rollback, native accounting and allocation failures. The
Phase 30 suite supplies the full scoped-buffer allocation sweep.

```sh
python -B tests/memory/ownership/ownership_audit.py --compiler dist/meo.exe
```

The [session cancellation project](../../tests/stdlib/network/tls_session.py)
runs the TLS session source with a gated test provider. It holds a worker
across reconnect and checks release order with normal and zero cleanup
budgets. The default command uses no network.

```sh
python -B tests/stdlib/network/tls_session.py --compiler dist/meo.exe
```

On WSL Linux, use the installed Linux compiler path. Only with explicit
live TCP approval, append `--wsl-loopback` for a separate check with the
installed TLS provider, a temporary localhost certificate and a server
bound to IPv4 loopback. It requires OpenSSL and Clang sanitizer runtimes.

## Negative controls and retained evidence

`tests/infrastructure/check_negative_controls.py` verifies that the allocator probe
explicitly reports an intentional 7-byte live allocation and exits with its
dedicated failure status. It also runs a rejected compile against a
pre-existing output and requires the output bytes to stay unchanged while the
first language diagnostic is reported.

Dependency-check negative controls remain in
`tests/infrastructure/check_architecture.py`: it injects forbidden and unapproved
edges, an obsolete exception and stale artifacts, and requires each to fail
for the intended reason.

The quick runner stops at the first failing command and retains a JSON record
containing the entry ID, command, return code, stdout, stderr and expected
result at `<evidence>/first-failure.log` (default under the system temporary
directory in `meo-test-evidence`). It does not delete the failing output
evidence. This was exercised during development: a missing embedded-file
path and a missing unwind runtime both left the full first-failure record.

## Live task inspection

Run `python tests/tooling/debugger/debug_tasks_tests.py --compiler dist/meo.exe`
with the native compiler and optionally `--lldb-dap`. The probe creates a
CLI package and uses the scheduler's heap accounting. It compares normal
execution, source stops with inspection enabled and disabled, and detach
while a worker waits on a local channel. A shutdown receipt requires
ordered cleanup and zero remaining heap bytes. A separate isolate run
checks an atomic stop, proxy isolation and retirement. Add `--profile` for
a first-inspection time and task memory reads. Use `--compare` with an
original 13.14 compiler to compare the same requests, including the
formerly truncated recursive stack.

Run `python tests/tooling/debugger/debug_task_pages_tests.py --compiler dist/meo.exe`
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

Run `python tests/tooling/debugger/debug_ownership_tests.py --compiler dist/meo.exe`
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

## Native test baselines

The [pinned inputs and reference measurements](../../tests/baselines/native)
are test data. Discovery uses the host header and SQLite reference files.
The sample generators also read the Windows discovery data, workflow
definitions and publication results. Preserve their original host and
version when comparing output. Write fresh reports to a scratch directory.
Regenerate a baseline only after reviewing the input pins and expected
changes. The [binding guide](../interop/binding-tools.md#reproduce-the-sample-archives)
describes the source archives.

## Meo author verification

Run `python -B tests/run.py --id bindgen` to verify [generated author inputs](../../tools/bindgen/README.md)
and the Python source audit. The generator itself is a Meo CLI.

Run the standalone build and CLI regression with
`python -B tests/interop/author/bind_documents.py --compiler <install>/meo --projects-only`.
For a historical comparison, use separate binaries and preserve both
fingerprints. The
[comparison guide](../../tools/bind/README.md) lists the required
reference inputs. Run the following against a private installation.
Use the platform executable suffix on Windows.

```text
python -B tests/interop/bindings/native_bind_tests.py --compiler <install>/meo --inputs dist
python -B tests/interop/bindings/native_bind_matrix.py --compiler <install>/meo --inputs dist --output <scratch>/matrix
python -B tests/interop/author/bind_scratch.py --compiler <install>/meo --probe <scratch>/matrix/tracked_release --inputs dist
python -B tests/interop/author/bind_distribution.py --compiler <install>/meo --reference <previous>/meo-bind --inputs dist
```

The matrix builds a separate allocation-tracked executable. Pass
`--reference <previous>/meo-bind` only when a previous C++ binary is available. The checkout builds Meo only.
On Linux and macOS run `tests/interop/author/bind_rules.py` with `--compiler`,
`--reference`, `--candidate` and `--sanitize`. macOS does not run LeakSanitizer.
The default instrumented author checks runtime invariants. Report a
supplementary `--release-probe` run separately. It retains allocation
tracking and output comparisons while omitting per-operation invariant
checks.
The distribution rehearsal uses private copies. It verifies the author
pin, runs the extracted commands and restores use of the original reviews,
project pin and consumer with their original compiler and author.

## Tests

To verify a packaged build from a checkout, use Python 3.12 and the matching
sources. For example, in PowerShell with the four staged files in `release`:

```powershell
python tests/distribution/release/check_release_candidate.py --archive release/meow-0.1.0-windows-x64.zip --vsix release/meo-0.1.0.vsix --engine --editor --code "$env:LOCALAPPDATA\Programs\Microsoft VS Code\bin\code.cmd"
```

For Linux or macOS, substitute the host tarball and an absolute path to
the native `bin/code`. Pass `--lldb-dap /absolute/path/to/lldb-dap` for
a nonstandard host adapter. On WSL, use Linux VS Code with WSLg and
`DONT_PROMPT_WSL_INSTALL=1`. A Windows editor attached to WSL is a separate
configuration. Omit both switches for just the installed CLI and LSP checks.
`--engine` selects native debugger tests and `--editor` runs both desktop
suites. The latter needs the VSIX, VS Code and working debugger.
On a locked Mac, `--editor --locked-mac` reports Undo as skipped if the
window lacks focus. It still checks the applied edits and restores the
original text. Leave the switch off to require native Undo. The direct
Apple LLDB probe signs only the temporary target for debugging.
The [CI guide](releases.md) explains how these archives are staged.

Full regression commands include:

```text
python tests/infrastructure/run.py
python tests/stdlib/packages/package_build_tests.py --compiler dist/meo.exe --cc dist/llvm/bin/clang.exe
python tests/stdlib/packages/stdlib_distribution.py --compiler dist/meo.exe --cc dist/llvm/bin/clang.exe
```

Allocation-failure sweeps and ASan lanes are separate evidence, not part of
the quick tier. Do not treat a passing quick run as a full cross-platform or
memory-safety proof.

---

[Compiler and contributor guide](README.md) · [Documentation index](../README.md)
