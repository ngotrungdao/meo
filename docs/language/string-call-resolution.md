# Phase 9.2 — Shared string call resolution

> **Status:** current · **Authority:** normative language design · **Owner:** strings

Phase 9.2 keeps the V1 [string rules](syntax.md#string-values). Calls use
`.` on a non-null string, take positional arguments and accept no type
arguments. The table remains the compatibility source until 9.3 loads
package declarations.

## Consumer trace

| Consumer | Receiver known at entry | Resolved information used |
| --- | --- | --- |
| `hint` in `sema_expressions.c` | A receiver type hint is known. Its arguments may still contain contextual literals. | Exact result type or its base value type. |
| `builtin_arguments` in `sema_specialization.c` | The receiver hint is `TEXT`. | Parameter types for generic discovery. Each argument is discovered later. |
| `builtin_method` in `sema_flow.c` | A simple receiver read has type `TEXT`. | The strict parse effect supplies `ConversionError`. Receiver and argument evaluation, including allocation failure, remain in the flow walker. |
| Resource and suspension analysis | A checked expression or generated call has established its receiver and evaluated arguments. | String calls borrow their receiver and string arguments synchronously and have no intrinsic suspension or resource target. Generic argument and callable checks still run. The existing resource and suspension walkers require no string-specific dispatch branch. |
| `emit_c_lower_string_method` | Semantic analysis has checked a `TEXT` receiver. | Provider, helper, parameter and result types, parse mode and workspace need drive C emission and helper selection. Reachability still prevents dead methods from selecting native code. |

The [resolved record](../../compiler/src/core/compiler_internal.h) is embedded in
the call expression. `resolve_string_call` validates the name, generic
arguments, nullable access, labels and arity in the same order as V1, then
copies the table's provider, helper, result and parameter types into that
record. The table row remains its target identity and source location stays
on the record. The record also distinguishes strict parsing, synchronous
string borrows, intrinsic allocation and suspension effects. Type probes
can fill it without evaluating receiver or argument expressions. Literal
types are still chosen when generic discovery and argument checking run.
Specialization copies carry their own record in their AST copy.

No record allocation, global target cache or package pointer was added.
Each source build owns its expressions through the existing compiler arena.
Successful and failed builds release the arena in
[compiler.c](../../compiler/src/core/compiler.c). String operations have no
intrinsic suspension or resource ownership transfer. The flow pass keeps
its conservative allocation-failure edge for the entire method expression,
including receiver and argument evaluation.

## Verification

Candidates were built with [scripts/build.py](../../scripts/build.py) from
the current source and unchanged stdlib revision 30. Windows and WSL
candidates are in `tiny/phase9/9.2/{windows,linux}/`. The Mac candidate is
in `~/meo-baselines/9.2-candidate/macos/`, built from an isolated copy of
the pinned source with the five changed compiler files staged into it.
The [9.1.1 pairs](../records/phase-9/phase-9-baseline.md#911--compiler-and-standard-library-pairs)
remain the reference.

On each of Windows, Linux WSL and macOS:

- [string_method_tests.py](../../tests/fixtures/string_method_tests.py)
  passed 58 isolated calls, the no-import interaction program and 73
  rejection cases. It checks result types, selected helpers, runtime behavior,
  diagnostic locations and preservation of C output after rejected builds.
- [compare_phase9_resolution.py](../../tests/harness/compare_phase9_resolution.py)
  emitted six byte-identical C programs from a shared source and installed
  package path and matched all 73 diagnostics exactly. The sixth program
  imports two packages that both declare `parseInt64` while also calling
  the built-in string method. The combined interaction program covers
  exceptions, dead functions, static initialization and throwing arguments.
- [runtime_selection.py](../../tests/harness/runtime_selection.py) passed
  dependency and native selection, Unicode, and four executable cases. Its
  runtime allocation attempts remained 0, 11, 12 and 14 for minimal, list,
  case and task respectively. The saved 9.1.7 C files contain temporary
  source and installed provider paths, so exact comparisons use the shared
  paths in the comparison harness.
- [run_phase9_compiler_probe.py](../../tests/harness/run_phase9_compiler_probe.py)
  passed repeated successful and rejected builds in one process, then all
  354 compiler allocation failure sites. It reported no live arena
  allocations after each build or failure on any host.

Run the candidate checks from the repository root with
`python3 tests/fixtures/string_method_tests.py --compiler <candidate> --cc <clang>`,
`python3 tests/harness/compare_phase9_resolution.py --reference <reference> --candidate <candidate>`,
`python3 tests/harness/runtime_selection.py --compiler <candidate> --cc <clang> --save-c <scratch>`
and `python3 tests/harness/run_phase9_compiler_probe.py --cc <clang>`.
On Windows use the direct Python installation and bundled Clang recorded in
the [Phase 9.1 comparison record](../records/audits/remaining-stdlib-boundary.md#phase-91-comparison-record).
The runtime-selection package build needs a workspace temporary directory
and an elevated run on that host. The allocation probe compiles current
compiler sources, while the other three commands use the installed candidate.

The resolved record does not yet read declarations from installed packages.
That is the purpose of 9.3. The tests cover the absence of new compiler
arena leaks and baseline executable allocation parity. They are not a
substitute for the later sanitizer and full V1 compatibility gates.
