# Phase 19A - Final values

> **Historical record.** See the [roadmap](../../roadmap.md#phase-19a--final-declarations-and-single-assignment)
> and [current rules](../../language/syntax.md#final-values).

## Decisions and implementation

The approved contextual modifier preserves existing identifiers. An explicit
initializer is required for locals. Value parameters start initialized.
Strong bindings are already permanent. Weak and embedded bindings retain
their existing rules and reject the modifier. No new pointer lifetime,
collection freeze, native qualifier, transfer or runtime owner is introduced.

Module declarations reuse the function name index, import visibility and
reachability. A declaration caches its verified result in the compilation
arena. Scalar reads lower to typed literals. Aggregate reads materialize
ordinary values on demand. No process-wide owner holds an evaluated string
or struct. Floating constants require finite results. Integer shifts remain
outside the language. Evaluation has a 256-level recursion guard.

A constructor tracks possible empty and initialized paths per field.
Declaration initializers run after the base call. Throwing exits do not
satisfy normal exits. Loops, protected bodies with catches and finally
blocks cannot establish a first write. A lambda before initialization is
conservatively rejected. Class copies and struct assignments keep existing
ownership and cleanup paths. Class statics retain isolate-local lazy storage.

The native boundary retains C `const` and scoped borrows. Fixed array bounds
can use verified positive integers. `verify-constants --finals` opts in to
a new public declarations file. Default reports remain unchanged.

## Adoption

The process package names its status radix and closed-state text privately.
Paths, platform errors and environment-derived values remain runtime data.
The package fixture exports binary size units through a locked dependency.
Phase 20 still needs library foundations for filesystem work, structured
data, process tooling and diagnostics before porting the author tool.

## Verification

Use the [project tests](../../../tests/harness/final_tests.py) with
`--compiler` pointing at the installed compiler. Add `--sanitize` on POSIX.
The allocation harness checks both one-shot and persistent denial. A child
task may report an unobserved allocation exception while the parent returns
success. That case still requires the expected output and zero live bytes.
The quick tier supplies intentional leak and failed-publication controls.

## Matched program measurements

Each row is one unsanitized observation. The control spells the same work
with mutable locals, ordinary fields and literals, using the same installed
compiler. This comparison isolates declaration choices within the new
toolchain. It cannot measure a compiler-wide regression against an older
binary. The timings in milliseconds include process startup. Build covers
Clang compilation and linking of the instrumented executable.

| Host | Case | Emit | Build | Run | C bytes | Executable bytes | Peak tracked bytes | Attempts |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Windows x64 | Mutable | 44.73 | 670.25 | 421.36 | 247342 | 100864 | 312 | 10 |
| Windows x64 | Final | 37.59 | 664.23 | 570.28 | 247347 | 100864 | 312 | 10 |
| WSL Linux x64 | Mutable | 7.13 | 271.91 | 1.27 | 246362 | 75488 | 312 | 10 |
| WSL Linux x64 | Final | 7.40 | 272.77 | 1.23 | 246367 | 75488 | 312 | 10 |
| macOS arm64 | Mutable | 6.47 | 64.30 | 95.29 | 248234 | 92584 | 312 | 10 |
| macOS arm64 | Final | 5.74 | 63.47 | 96.89 | 248239 | 92584 | 312 | 10 |

A second Windows observation put the mutable and final runs at 791.50
and 663.28 ms respectively. The direction reversed. No stable timing
difference can be inferred from these samples. Both builds produced
identical executable sizes and peaks within each host pair.

## Reproduction

Run the quick tier, the project tests and the
[Phase 19 checks](../phase-19/practical-interop.md#reproduction), adding
`constants fixed-fields` to the installed matrix. Run
`debug_evaluate_tests.py` with the installed compiler and a host LLDB
adapter. For the same-process compiler probes use the following arguments
with the appropriate host Clang.

```text
python -B tests/harness/run_phase9_compiler_probe.py --positive tests/fixtures/final_compiler.meo --negative tests/fixtures/reject_final_cycle.meo --negative tests/fixtures/reject_final_field.meo --cc dist/llvm/bin/clang.exe
```

## Host results and boundaries

| Check | Windows x64 | WSL Linux x64 | Experimental macOS arm64 |
| --- | --- | --- | --- |
| Quick tier, distribution manifest, intentional leak and rollback | Pass | Pass | Pass |
| Project, locked imports, repair and exported library rollback | Pass | Pass | Pass |
| Compiler allocation failures and subsequent reuse | Pass | Pass | Pass |
| Runtime allocation denials, 57 sites including control, both modes | Pass | Pass | Pass |
| Nested struct peak bytes / task and unwind peak bytes | 440 / 1200 | 440 / 2208 | 440 / 1432 |
| LLDB read-only evaluation and allocation ledger | Pass | Pass | Pass |
| ASan and UBSan on the allocation probes | Unrun | Pass | Pass |
| LeakSanitizer | Unrun | Enabled | Disabled |

The Windows guard remained enabled. The Linux debugger used an extracted
Ubuntu LLDB 21 adapter and libraries in the temporary workspace. macOS
used the Xcode adapter. Editor asset checks and protocol tests do not
establish interactive UI coverage. The debugger inspects materialized
final locals. Inlined values without storage have no standalone frame slot.

The quick tier caught an unlisted read of the invocation's function list
for cycle diagnostics. The reviewed edge is now explicit. A separate
Linux probe initially accepted a nested write rooted at a module constant.
Walking all value fields to the root fixed it. Check, build and editor
diagnostics now reject that case and preserve published output. Windows
and Linux native compatibility passes preceded the last nested-write fix.
Both hosts repeated the affected project checks and quick tier afterward.
No stress, live TCP or 10.10 rerun was performed.

All three hosts passed the mutable and folded debug/release comparison,
completion, references, rename, imported definition, scalar hover, formatter
idempotence, static failure without retry and the isolate and weak-key test.
A final pair field initialized from a folded module expression read as 12
under LLDB on each host. The debugger continued to reject assignment.
Module cycles retain the existing import-cycle diagnostic. Final-value
cycles within an import graph report the active dependency chain.

The installed matrix passed constants, fixed fields, practical, ordered
and advanced replies, reply text and delivery on each host. Each author
suite rejected 33 invalid contracts. Installed canvas, SQLite and LVGL
consumers passed without Python on the consumer path. SQLite finished
at zero tracked bytes and the eight-event LVGL queue closed with zero
live entries. The compiler probes observed three allocation failure
points per diagnostic sequence and successful reuse. These results cover
the exercised cases and do not prove absence of leaks in arbitrary programs.
