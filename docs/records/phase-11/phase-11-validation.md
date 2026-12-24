# 11.9 — Language validation without C output

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

## Scope and inventory

The [inventory](phase-11-failure-sites.tsv) pins the file, line and statement
of every direct compiler failure in compiler/src/codegen/c at be0c882 (11.8).
It counts sites individually, including repeated diagnostics. Calls in emitted
runtime code and failures raised inside existing semantic helpers are outside
this count. To check the snapshot, search the pinned C and header files for
calls to fail, fatal_error, syntax_error and declaration_error.

| Classification | Sites | Responsibility |
| --- | ---: | --- |
| Language | 241 | Decisions about a Vo4 program |
| Target or ABI | 40 | Export collisions, native contracts and target availability |
| Lowering invariant | 18 | Missing resolved helpers, invalid internal representations |
| Operational | 10 | Formatting, staging, measuring and writing output |
| Total | 309 | 31 files |

The last column identifies the semantic function replacing each of 34 direct
language failures across nine files. The other 68 backend failures remain in
place. The remaining 207 language sites have a first follow-up milestone.
The 87 ownership and lifetime sites need receiver validity, capture, borrow,
transfer or cleanup facts in 11.10. Seven effect and initialization sites
need the suspension graph or static dependency order in 11.11. For the other
113 sites, 11.12 must represent typed operands, conversions, switch arms,
dispatch, source origins and evaluation order before 11.13 can retire the
corresponding lowering decisions. Revisit overlapping cases with each pass.

## Inputs to the shared checks

[Semantic validation](../../../compiler/src/sema/sema_validation.c) uses existing
build-scoped objects. The [semantic walk](../../../compiler/src/sema/sema_specialization.c)
visits ordinary bodies and argument-free expressions during compiler_check_sources.
It uses the existing scopes, contextual widths, flow and argument binder.
The internal report path returns before emit_program. The emitting path calls
the same decisions at the original points in evaluation order, keeping normal
specialization discovery selective. No additional C pass, runtime allocations,
public API, syntax or library revision change is required.

| Family | Facts available before emission | Decision |
| --- | --- | --- |
| Assignment | Destination kind, local binding, ownership, nullable storage and conditional flag | Check replacement and conditional target eligibility |
| Expression | Expected type, resolved base type, contextual numeric width and presence | Check local lookup, optionality and type agreement |
| Conversion | Primitive method result, type arguments, access token and arguments | Validate numeric conversion syntax |
| Constructor | Default constructor, opacity, ordered fields and supplied arguments | Check each slot before its value and check trailing arguments last |
| Field | Resolved member, writability, declaring type and exception status | Reject immutable writes |
| Call | Local callable signature, resolved function, visibility and entry name | Reject non-callable locals and unavailable targets |
| Parameter | Bound argument, signature slot and label | Check typed inputs, callable arity and labels |
| Collection | Receiver tag, selected operation and argument chain | Check list, map and set arity while preserving separate index and algebra paths |

The assignment pilot compared an accepted nullable write and rejected ordinary
and indexed conditional writes against the original Windows emitter before
removing its duplicate decision. The [paired harness](../../../tests/harness/phase11_validation.py)
compares the 11.8 CLI, the check-only probe and the new CLI for each family.
It requires the first diagnostic including path and line, retained destination
bytes on failure and identical C on success. Multi-error inputs exercise order.
Each check closes the input, verifies the report and tests compiler cleanup.
The validators borrow their inputs and retain no pointers after teardown.

This remains a partial semantic checker. The value comparison covers resolved
literal, local, field, call and method positions. Compound expressions, some
native and ownership adapters, contextual nulls and control flow still depend
on later decisions. First-error parity across arbitrary combinations of those
paths remains open. Use the V1 [rule hierarchy](../../language/specification.md#which-rule-governs)
and [ownership rules](../../language/ownership.md) as the authority.

## Verification

Windows, Linux WSL and macOS ran sequentially. Each passed 35 paired cases
across eight families, 88 compatibility cases, nine CLI rejection comparisons,
five call paths, four lifetime probes and nine architecture controls.
The dependency graph has 250 inputs, 4,988 edges and 668 policy entries.
The new edges cover report-mode traversal and the existing visibility check.

| Host | Compiler bytes 11.8 → 11.9 | Call peak bytes | Final tracked bytes |
| --- | ---: | ---: | ---: |
| Windows | 1,292,800 → 1,294,848 | 362 | 0 |
| Linux WSL | 1,291,928 → 1,295,192 | 362 | 0 |
| macOS | 1,169,976 → 1,187,416 | 346 | 0 |

The success, rejection and success sequence peaked at 360,448 bytes with
22 allocation attempts and zero final bytes per host. Same-path C matched
11.1 and the repeated build. Basic and text C matched 11.8 after normalizing
only installation and scratch paths. The [host record](phase-11-validation.json)
contains toolchains, compiler and stdlib hashes, single-run timings and sizes.
Removing an unused list flag after initial testing produced identical Linux
binaries. Windows differed only at two copies of the build timestamp. The
record retains the measured hash and the final Windows rebuild hash. The
rebuild passed all four probes and 35 paired cases again.

WSL repeated the four probes and all 35 check-only cases with AddressSanitizer,
UndefinedBehaviorSanitizer and leak detection. macOS leaks reported zero
leaked bytes for the context sequence, nullable assignment and map arity
rejection. Windows used tracked allocations. These bounded checks exclude
stress runs, live TCP and fault sweeps.

## Reproduction and rollback

Build separate revision 49 installations from be0c882 and the candidate.
Use fresh directories and the retained 11.1 host baseline for the rule matrix.
From tests/harness run the following scripts with Python one at a time.
On Windows supply the toolchain directory to phase11_context.py with --llvm-root.

```sh
python3 -B check_architecture.py
python3 -B phase11_context.py --save probe
python3 -B phase11_validation.py --reference "$old" --candidate "$new" --probe probe/compiler_context_probe.exe --save checks
python3 -B phase11_diagnostics.py --reference "$old" --candidate "$new" --save cli
python3 -B phase11_capabilities.py --reference "$old" --candidate "$new" --save caps
python3 -B phase11_rules.py --candidate "$new" --base "$base" --record ../../docs/design/phase-11-baseline.json --save rules
python3 -B phase11_baseline.py --source ../.. --compiler "$new" --reference "$old" --save compare
```

For WSL repeat the context command with --sanitize in a fresh directory,
then point the validation run at that probe with ASAN_OPTIONS=detect_leaks=1.
On macOS use /usr/bin/leaks --atExit -- with the probe alone and with
--check followed by a fixture path. To roll back, restore the matched
11.8 pair from context10/windows or 11.8-type001/install on POSIX.
