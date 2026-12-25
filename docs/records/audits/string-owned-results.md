# Phase 9.4 owned string results

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

## Contract

Revision 31 adds `string.trim` and `string.trimSpace` to the default binding
index. Both resolve to typed `std.text` declarations returning `string` and to
the same native helper, `meo_text_trim_into`. A resolver-free build uses the
generated V1 declarations and embedded helper selection. The two compiler
method rows and obsolete `meo_text_trim` helper were removed in 9.4.7.

The helper receives `MeoTextResult`, a pointer to one compiler-tracked, initially
empty `MeoString` slot. Generated C creates and tracks that slot before the call,
so failure during allocation or append leaves a value the normal cleanup path
can release. The helper synchronously borrows the receiver as `MeoTextSpan` and
appends the selected bytes to the slot. It never stores the borrowed pointer.
`meo_text_append` invalidates views when growing storage. Normal expression
lowering transfers the owned result once; cleanup releases it on failure.
The package helper and result sink do not add a public C ABI symbol.

The two package functions also remain callable as qualified functions. The
default method binding preserves the V1 spellings and rejects invalid calls
at the original source location. The index and each provider manifest use
revision 31 as a matched installation unit. Retain the revision-30 compiler
and distribution pair for rollback and diagnostic comparisons.

## Verification

Windows, Linux WSL and macOS builds used the revision-31 candidate compiler
with its matching distribution. On each host:

- `check_default_bindings.py` validated the three default entries and shared
  helper mapping.
- `check_phase9_trim_owned.py` compiled and ran
  `phase9_trim_owned.meo`. Cases cover empty and whitespace-only input,
  unchanged text, multibyte text, embedded NUL, an owned local, a result that
  outlives a temporary `readUtf8` receiver, and mutation and resizing of the
  original buffer. Emitted C contains one selected helper definition and a
  tracked result before each helper call.
- `string_method_tests.py --owned-trim` passed 58 individually emitted methods
  and 73 rejection cases.
- `compare_phase94_trim.py` compared the revision-30 and revision-31 pairs on
  the same source path. Six invalid `trim` and `trimSpace` calls produced exact
  matching diagnostics and source locations; failed builds preserved existing
  C output.
- `runtime_selection.py` passed with allocation attempts 0, 11, 12 and 14 for
  minimal, list, case and task programs.
- `run_phase9_compiler_probe.py --positive tests/fixtures/phase9_trim_owned.meo`
  passed 3476 injected compiler allocation-failure sites with no live arena
  allocations.

On WSL, an AddressSanitizer compiler with leak detection passed the installed
provider fixture. The emitted fixture C also passed AddressSanitizer and
LeakSanitizer.

## 9.4.4–9.4.7 verification

The final revision-31 candidate was rebuilt on Windows, Linux WSL and macOS.
All three hosts passed:

- `check_phase94_flow.py`: chained transformations, a throwing receiver and
  argument, catch/finally execution, and ordinary trim calls in atomic and
  finally contexts. The language's existing suspension and native-call
  restrictions remain in force in those contexts.
- `check_phase94_allocation.py`: the same source under the retained 9.1.1 V1
  compiler and final package compiler made **5 runtime allocation attempts
  each**. Every measured site was injected with a single failure and a
  persistent failure. The probe detected no live allocation or accounting
  mismatch, including when an earlier trim result was already allocated.
- `check_phase94_replacement.py`: the installed native helper changed and was
  restored with one compiler binary. Both aliases followed the change; each
  emitted C program contained one live `meo_text_trim_into` definition and no
  obsolete `meo_text_trim` definition. Restoration selected the original body.
- `compare_phase94_trim.py`: six exact V1 rejections and unchanged prior C
  output after each failed build.
- `check_phase9_trim_owned.py` and `string_method_tests.py --owned-trim`:
  independent result ownership, 58 method spellings and 73 diagnostics after
  the compiler rows were removed.
- `runtime_selection.py`: selected dependencies and the unchanged 0, 11, 12
  and 14 allocation attempts for minimal, list, case and task programs.
- `run_phase9_compiler_probe.py --positive tests/fixtures/phase9_trim_owned.meo`:
  3487 injected compiler allocation failures with zero live arena allocations
  after the two rows were removed.

The final WSL compiler passed AddressSanitizer and LeakSanitizer while emitting
the flow and owned-result fixtures. Their generated C executables also passed
both sanitizers. The normal runtime probe's allocation ledger checks cleanup
on all three hosts; the sanitizer run supplies an independent heap check.
