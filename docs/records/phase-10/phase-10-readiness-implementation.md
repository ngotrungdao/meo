# Phase 10.5 readiness implementation and memory gate

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

The compiler accepts the [approved module declaration](phase-10-readiness.md)
and the existing manifest syntax. Install this compiler with the same revision
46 library used for 10.3. That version used a manifest for net. [10.6](phase-10-tcp-source.md) moved it into source at revision 47.
No public C ABI, runtime owner layout, scheduling or cleanup code changed.

## 10.5.1 Source and manifest fixtures

[Signal](../../../tests/fixtures/ready_source.meo) declares a zero-argument
factory, a typed suspending factory, a query and close in a second unit.
The [same caller](../../../tests/fixtures/ready_signal.meo) runs against this
unit and a manifest-only installation. The [ordinary transport exercise](../../../tests/fixtures/package_independence_tests.py)
uses all seven shapes in a renamed dependency beside std.net. It moves
the declaration into the package's own Meo module while retaining the
header and manifest file selection. Neither path introduces a socket name
or package-specific operation into the compiler.

## 10.5.2 Discovery and diagnostics

[Module loading](../../../compiler/src/core/compiler_modules.c) reads the import
graph and queues declaration parsers in source order. This lets an importer
use an owner defined in a later unit, including a forward reference in the
owner's own module. A token walk looks for the contextual sequence at
module scope, ignoring comments, literals and nested bodies. The ordinary
[parser](../../../compiler/src/frontend/parser.c) resumes after the bound block.
The compiler arena owns the queue, tokens, parameters and registrations.
No provider object survives a compilation.

Source and metadata share parse_readiness, the existing ReadyType and ReadyOp
registries, receiver lookup and selective imports. One module cannot declare
a second provider, even by mixing both forms. The duplicate diagnostic
identifies the first provider. The fixture rejects the second provider
on line 3, a repeated owner on line 4, a bad parameter on line 6,
an unknown receiver or invalid C name on line 7 and a repeated method on
line 8. Rejected emissions preserve the previous C bytes.

## 10.5.3 and 10.5.4 Checks and lowering

[Type lookup](../../../compiler/src/frontend/parser_types.c) resolves the
owner in its declaring module. Keep exact strong-local construction,
positional argument checks, timeout rules, write versus read access and
suspension analysis from the [signature map](phase-10-readiness.md#1041-signature-mapping).
The source test rejects weak locals, copies, capture, generic storage,
invalid argument types and atomic waits. A live provider needs inline C.
The C compiler checks actual callback types against the existing step and
provider interfaces during a native build. Emitting C alone does not
type-check arbitrary C bodies. A mismatched query callback in a locked
build must leave the old executable and lock intact.

[Existing lowering](../../../compiler/src/lowering/emit_c_builtin_receiver.c)
tracks the owner before acquisition and evaluates arguments once in
source order. Temporary text stays managed across retries. Only a counted
view is borrowed during a step. A throwing argument prevents submission.
The signal callback checks all three argument tags and the three input
bytes on every invocation. Both the ordinary Signal caller and the stress
caller require byte-identical emitted C across declaration forms before
test instrumentation.

## 10.5.5 Hard memory gate

**Stop the migration if any check below fails or is skipped on a required
host.** Do not accept a timing improvement in place of cleanup evidence.

- The [ledger](../../../tests/fixtures/allocation_probe.c) must accept a clean
  process and catch an intentional seven-byte leak with exit 98. The
  [compiler probe](../../../tests/fixtures/compiler_cleanup_probe.h) must
  return to zero live allocations after success, malformed declarations
  and every single and persistent allocation failure. A failed build must
  not leave owner names in the next compilation.
- The [Signal provider](../../../tests/fixtures/ready_signal.h) rejects double
  acquisition, double release, release while armed and unbalanced registration.
  Require zero live handles and subscriptions at drain. The runtime's
  [shutdown checks](../../../runtime/concurrency/isolate_runtime.h) cover pending
  waits, operations, heap charges, request slots and buffer bytes.
- [Stress](../../../tests/fixtures/ready_stress.meo) exercises a throwing
  argument, rejection before acquisition, partial acquisition, partial arm,
  stale notification, timeout, immediate and ordinary retry, explicit release
  failure followed by repeated close, cancellation and reuse. The 32-round
  run must complete exactly 225 acquisitions and releases and 160 arms and
  disarms. Failure sweeps use one round so every allocation position is
  reachable without requiring a failed run to complete the full workload.
- The test modifies only a disposable copy of emitted C to close handle 13
  after registration and before parking. This checks deferred release at
  the exact boundary without allowing illegal Meo owner capture. It also
  checks pending operations and charges at provider drain. The hook tests
  a deterministic interleaving, not every possible OS scheduling race.
- Run validation with real TCP and the renamed package in addition to
  synthetic handles. Require zero live sockets after reactor shutdown.
  Run ASan and UBSan on both POSIX hosts, WSL leak detection, separate
  macOS leaks checks and Windows ledgers and handle checks.

## 10.5.6 Reproduction and results

Build with [scripts/build.py](../../../scripts/build.py) in separate directories
using the [10.1 host flags](phase-10-native-audit.md#1011-frozen-pairs).
Test installations are `tiny/phase10/10.5-r46/windows`,
`tiny/phase10/10.5-r46/linux` and `$HOME/meo-baselines/10.5-r46/install`
on macOS. Use the adjacent library. Roll back by selecting the unmodified
10.3 pair and retaining manifest declarations. Older compilers do not
recognize the new block.

From the repository root use the host Python interpreter with the following
arguments. Replace COMPILER and CC with the matching executable paths.
Create separate writable scratch directories before running.

```
tests/harness/check_ready_factory.py --compiler COMPILER --cc CC
tests/fixtures/package_independence_tests.py --compiler COMPILER --cc CC --readiness-only
tests/harness/check_provider_catalog.py --compiler COMPILER --cc CC
tests/harness/run_phase9_compiler_probe.py --cc CC --run-generated
tests/harness/run_runtime_cases.py --compiler COMPILER --cc CC --scratch DIR --async-audit --test-case tcp tcp_async tcp_flow
tests/harness/run_rejection_tests.py --compiler COMPILER --scratch EMPTY_DIR
```

The [factory test](../../../tests/harness/check_ready_factory.py) checks
source replacement and byte-identical restoration. Transport changes the
live query result from 42 to 87 and back, preserving the compiler digest,
loopback byte 73, standard listener and lock. On Windows run disposable
copies of the transport executable because a recently exited image can
remain mapped during replacement.

All three hosts passed the gate. Counts below apply in **each** failure
mode, single and persistent. TCP counts reflect the measured run and can
vary with scheduling.

| Host | Manifest | Source | Stress round | tcp | tcp_async | tcp_flow |
| --- | --- | --- | --- | --- | --- | --- |
| Windows x64 | 100 | 100 | 49 | 94 | 121 | 189 |
| Linux WSL x64 | 100 | 100 | 49 | 94 | 122 | 194 |
| macOS ARM64 | 100 | 100 | 49 | 96 | 122 | 229 |

Each host passed the intentional leak control, the exact 32-round totals,
the two-position readiness compiler sweep, the 20-position resolver-free
compiler sweep and 772 rejection checks (711 individual cases, one
multi-file case and 60 module cases). No live registration, resource
or outstanding operation was reported at shutdown.

- Windows `tests/fixtures/standard_package_tests.py` kept 52 handles
  stable through 1,087 compiler/package failures and 187 revision-mismatch
  failures. Windows used accounting and handle checks without sanitizers.
- Repeat the factory test with `--sanitize` on WSL and macOS. Set
  `UBSAN_OPTIONS=halt_on_error=1` and `ASAN_OPTIONS=detect_leaks=1:halt_on_error=1`
  on WSL. On macOS disable ASan leak detection and add `--leaks` to
  check separate unsanitized binaries. All four macOS programs reported
  zero leaked bytes. ASan has limited support for context switches.
- Both POSIX hosts passed `tests/harness/run_c_export_sanitizers.py --cc CC --sanitizers`
  with C/C++ ABI checks and intentional use-after-free and overflow controls.
  WSL also detected the deliberate leak. No production leak was detected
  in these runs. This evidence covers the tested paths and interleavings.
