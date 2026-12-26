# Phase 11.18 — Consolidate verification

> **Status:** current · **Authority:** verification procedure · **Owner:** verification

> **Historical revision record.** Current installation and build commands are in the [installation guide](installation.md). The commands, paths, versions and sizes below are evidence for this revision, not current setup instructions.

**Status — complete.**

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
- **matrix** — package, diagnostics, native flow and distribution contracts.
- **fault** — every-allocation-site sweeps such as CLI status and class copy.
- **scale** — large generic/acceptance matrices.
- **platform** — Linux, macOS and Android-specific driver and native suites.

Fault sweeps, scale matrices and platform/toolchain audits are never part of
the quick tier. The inventory records their prerequisites explicitly so a
missing NDK, KVM, Clang, reference compiler or platform host is visible
before a test starts.

## Lightweight development suite

`tests/harness/run_quick.py` reads only `tier: quick` entries and runs them in
repository order. It resolves Python, compiler, C compiler, installation,
stdlib and dist paths for the inventory commands. It can list the tier with
`--list` and accepts alternate `--compiler`, `--cc` and `--evidence` paths.

The quick tier currently contains:

- dependency architecture and its embedded negative controls;
- readable-runtime and embedded-snapshot freshness;
- standard default-binding catalog;
- versioned distribution manifest;
- external declaration compatibility;
- non-network async runtime smoke (tasks, channels, atomics, async operations and backends);
- intentional-leak and failed-build output-preservation negative controls.

The async smoke runs normal fixture outputs and targeted lifecycle probes without
allocation-fault sweeps. The full counted allocation audit
(`tests/harness/run_runtime_cases.py --async-audit`) and sanitizer lanes remain
longer regression checks outside the quick tier.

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
