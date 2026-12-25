# 11.2 — V1 rule and implementation review

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

**Decision.** Preserve the language and ABI at the [11.1 source revision](phase-11-baseline.md).
One leading-digit case violates the written rule. Two other Unicode cases
need a design decision. Observed acceptance in the [test harness](../../../tests/harness/phase11_rules.py)
records compatibility only. See the [findings](#findings) before changing the lexer.

## Rule index

Apply the [V1 hierarchy](../../language/specification.md#which-rule-governs) and the
[foundational decisions](../../language/master-specification.md). The index uses the
[master families](../../language/master-specification.md#18-historical-decision-register-and-supersession-notes)
at their published granularity. The source register groups historical IDs
without individual rule texts. No missing historical text was reconstructed.
Keep the [L1–L36 IDs](../../history/urgent-refactor-limitations.md#limitations-after-8610) and
[existing compliance matrix](../../language/specification.md#v1-feature-compliance-matrix).

Implementation names below are stems under [frontend](../../../compiler/src/frontend),
[sema](../../../compiler/src/sema), [C emission](../../../compiler/src/codegen/c)
or [runtime](../../../runtime). Each evidence pair gives an accepted
program followed by a rejection or runtime failure. Names refer to
[fixtures](../../../tests/fixtures) or inline cases in the harness. The
[result ledger](phase-11-rules.json) identifies exactly what ran. A dagger
marks source review only. One pair exercises a boundary within a family.

### 11.2.2 — Tokens and source paths

| Approved boundary | Implementation | Positive / negative evidence |
| --- | --- | --- |
| [Identifiers](../../language/syntax.md#identifier-rules), VD. Letters, case and digits after the first character | lexer name_start, advance and valid_utf8, parser_names module and symbol checks | letter / ascii_digit. Also see unicode_digit, symbol and combining below |
| [Reserved operators](../../language/syntax.md#operators) and [contextual readiness](../../language/syntax.md#native-readiness-declarations) | parser_names reserved_name, parser_symbol | context / reserved |
| [Literals](../../language/syntax.md#literals), [comments](../../language/syntax.md#comments), OP. One scalar after escape processing, comment termination, arithmetic `*`, `/` and `%` | lexer advance, parser_expressions, emit_c_operators | operators / reject_char4_escape, reject_char4_multiple, comment |
| [Interpolation](../../language/syntax.md#string-interpolation), SR. Evaluate once in order and clean up on a throwing substitution | parser_expressions, emit_c_expressions, string_sink_runtime and std.text | phase96_templates includes success and throwing Stop |
| Source paths are separate from token bytes | Host CLI source loader then lexer | path uses an ASCII program at đường.meo. ascii_digit uses an ASCII path and an invalid name |

The path test reaches successful C emission. It makes no claim about module resolution,
path normalization or executable naming. The comment test checks the unterminated
block diagnostic. Documentation-comment semantics remain unspecified.

### 11.2.3 — Values and conversions

| Approved boundary | Implementation | Positive / negative evidence |
| --- | --- | --- |
| [PT, contextual literals and fixed widths](../../language/syntax.md#literals) | sema_types, emit_c_expressions | integer_widths / reject_int8_literal_overflow |
| [No automatic promotion](../../language/types.md), typed operands and assignment | sema_expressions, emit_c_operators, emit_c_assignment | integer_widths / mixed, narrow, reject_integer_width_mismatch |
| [Checked arithmetic](../../language/syntax.md#numeric-conversions) | emit_c_operators and generated runtime checks | integer_widths / integer_widths_overflow, integer_widths_div_overflow, zero_divisor |
| Explicit to/tryTo conversions require a present receiver and no arguments | emit_c_expressions, sema_types | numeric_conversions / reject_numeric_conversion_argument, reject_numeric_conversion_nullable_receiver |
| [NS, presence proofs](../../language/syntax.md#nullability) expire across invalidating control flow | sema_flow, emit_c_assignment | nullable_promotion / reject_promote_branch |
| [EN, FL, PM, enum identity, flag precedence and unique patterns](../../language/syntax.md#enums-and-switch) | parser_expressions, emit_c_operators, emit_c_statement_control | enums_basic, flags_basic, switch_basic / reject_enum_implicit_conversion, reject_flags_precedence, reject_switch_duplicate |

The int8 literal 128 fails during compilation. An int8 and int16 mixed sum
fails with expected int8, got int16. The three arithmetic faults compile,
exit 1 with `MEO integer arithmetic error` and return to zero tracked bytes.
No widening, wrapping or saturation rule was added.

### 11.2.4 — Declarations and initialization

| Approved boundary | Implementation | Positive / negative evidence |
| --- | --- | --- |
| [OOP, AC, constructors and virtual contracts](../../language/syntax.md#abstract-classes-and-interfaces) | sema_classes, emit_c_construction, emit_c_dispatch | constructors, abstract_interfaces / reject_nonvirtual_override, reject_override_visibility |
| [SV, struct substitution and value identity](../../language/syntax.md#struct-values) | sema_structs, emit_c_struct | generic_structs / reject_generic_struct_mismatch |
| [MD, PR, private access](../../language/classes-and-modules.md) and separate import visibility | sema_lookup check_member_access, compiler_modules | static_owner_write / reject_inherited_private, reject_static_private_write, reject_implicit_print† |
| [ST, isolate-local permanent static roots](../../language/ownership.md) and failed initialization | sema_classes, emit_c_static_cycles, emit_c_statics | static_owner_write, static_initializer_failure / reject_static_strong_reassignment, reject_static_cycle_self |

Direct static self-reference failed at compile time. The dynamic failure
fixture printed 13, failed, failed and 1. Only the first read ran the initializer.

### 11.2.5 — Calls and substitutions

| Approved boundary | Implementation | Positive / negative evidence |
| --- | --- | --- |
| [FN, GN, direct overloads, inference and explicit type arguments](../../language/syntax.md#generic-functions) | parser_generics, parser_generic_validation, sema_specialization | generic_consolidation, generic_inference_pairs / reject_generic_inference_conflict |
| [TY, FC, callable aliases and bounds](../../language/syntax.md#generic-callable-references) | sema_callable, sema_specialization | generic_callable_aliases / reject_generic_callable_constraint, reject_generic_interface_constraint |
| [CO, collection element identity and iteration](../../language/iteration.md) | sema_types, sema_iteration, sema_flow | generic_consolidation, iterator_lifetime / reject_generic_collection_null_inference, reject_iterator_resource, reject_runtime_value |
| [RT, casts and weak observation](../../language/syntax.md#object-casts) | sema_flow, emit_c_expressions | smart_casts† / reject_cast_owner_escape |

The ordinary choose overload reads 42 while explicitly selecting the generic
overload returns null. That difference is intentional. Within the same generic
declaration, inferred and explicit calls agreed for contextual int8 arguments,
nullable strings, pair fields, callable aliases and weak views. A null argument
alone could not infer the weak list element type.

### 11.2.6 — Owner and cleanup trace

| Approved boundary | Implementation | Positive / negative evidence |
| --- | --- | --- |
| [SC, local strong roots](../../language/ownership.md#ownership-compliance-audit) remain permanent | parser_statements, emit_c_assignment, object_runtime | strong_scope_cleanup / reject_owner_reassignment, reject_strong_field, reject_strong_parameter |
| [CD, OD, fresh children and partial construction](../../language/ownership.md#composite-destruction-order) | emit_c_construction, object_runtime, embedded_runtime | embedded_lifetime, construction_partial / reject_embedded_transfer and throws from argument, base and derived stages |
| [CB, weak revalidation](../../language/ownership.md#32-weak-access-and-revalidation) | emit_c_assignment, object_runtime | nullable_revalidate / reject_cast_owner_escape |
| [CL, captures preserve ownership](../../language/functions-and-closures.md) | sema_callable, emit_c_closure, emit_c_statement_bindings | closure_owner_scope, generic_ownership_effects / reject_closure_rebind_inner |

An owner enters the cleanup stack before failure can leave an attached child
untracked. [meo_link_child](../../../runtime/memory/object_runtime.h#L494)
prepends each child. [meo_destroy_subtree](../../../runtime/memory/object_runtime.h#L609)
invalidates weak observations before reclamation. [meo_reclaim_subtree](../../../runtime/memory/object_runtime.h#L548)
descends through first_child and unlinks a leaf before releasing derived
then base fields. This yields newest-child-first postorder even when construction
stops early. The order is established by source inspection. The probes check
observable expiry and balance rather than recording every destructor invocation.
The suspended fallback in nullable_revalidate preserved the intervening write
`first:1`. The generic weak reference expired after its owning scope exited.

### 11.2.7 — Control and failure

| Approved boundary | Implementation | Positive / negative evidence |
| --- | --- | --- |
| [OP, FN, expression order](../../language/syntax.md#evaluation-order) and interrupted evaluation | emit_c_expressions, emit_c_operators | evaluation_order / throwing substitution in phase96_templates |
| [CF, PM, branch proofs](../../language/control-flow.md) and lexical cleanup | sema_flow, emit_c_statement_control | flow_consolidation / reject_promote_branch |
| [EX, cleanup across return, break and continue](../../language/functions-and-closures.md) | emit_c_statement_jumps, emit_c_exceptions, object_runtime meo_cleanup_to | finally_jumps / reject_finally_return, reject_finally_break, reject_finally_continue |
| [EX, throw, catch and rethrow](../../language/syntax.md#exceptions) | emit_c_exceptions, object_runtime meo_co_unwind | exception_rethrow / reject_exception_rethrow |

The saved return survived nested cleanup. A jump within a loop local to a
finally block is distinct from escaping the block. The rethrow preserved
the original payload 12. A rethrow outside a handler failed.

### 11.2.8 — Suspension and foreign access

| Approved boundary | Implementation | Positive / negative evidence |
| --- | --- | --- |
| [AT, EI, atomic and cleanup effects](../../language/concurrency.md) | emit_c_suspension, task_runtime | atomic_blocks / reject_atomic_yield, reject_atomic_transfer, reject_suspend_flow_cleanup, reject_suspend_constructor_yield |
| [TK, TC, TR, CS, SCH, owned tasks, switching and cancellation](../../language/concurrency.md) | sema_callable, task_runtime | suspension_weak, atomic_blocks / reject_task_detach†, reject_task_transfer† |
| [IS, IC, CH, message isolation](../../language/concurrency.md) | parser_types, sema_callable, channel_runtime, isolate_runtime | channel_generic_collections / reject_message_weak, reject_isolate_capture† |
| [RS, FFI, scoped borrows and transfer](../../language/syntax.md#conditional-native-ownership-transfer-pilot) | sema_resource_flow, async_operation_runtime | native_conversion_policy, transfer / reject_generic_resource_alias, reject_generic_resource_const, reject_generic_resource_invalid_release |
| [IO, final access](../../language/async-runtime.md#cancellation-and-shutdown-785) | retained_callback_runtime, async_operation_runtime | retained_callback including cancellation / reject_callback_stop† |
| [MA, OH, MV, allocation ownership and verification](../../language/ownership.md) | object_runtime and allocation_probe.c | strong_scope_cleanup / construction_partial throwing path and arithmetic faults |

The small C provider uses one static slot. On false the caller retains the
release obligation. On true the provider consumes it. The observed sequence
was false, true, true, false, 2. The provider aborts on a missed or duplicate
release. This check covers c_take_if_true only.

The [callback probe](../../../tests/fixtures/retained_callback_probe.h) waits for
provider drain, joins threads and checks live registrations, pending I/O and
heap charges. The [runtime](../../../runtime/concurrency/retained_callback_runtime.h)
separates abandoning a wait from the provider's final acknowledgement.
A stop request or timeout never grants permission to free active storage.
All hosts reached cancelled then native drained.

The master register also covers CT compile-time computation and EV/TM
[events and timers](../../language/io-and-native.md#12-static-state-events-timers-and-io).
Static cycle analysis is the specific compile-time check above. General
compile-time execution, event cursor behavior and timer cancellation have
no approved complete API and fixture pair in this review. Do not infer
their implementation from static evaluation or callback tests. The
[backend and ABI](phase-11-baseline.md#build-path) remain C99 and Clang.
The existing c_exports† fixture and reject_strong_parameter cover separate
adapter and managed-function boundaries. No export ABI rerun was made.

## Findings

These are historical observations. [11.7](phase-11-frontend.md) resolves F1 and preserves existing symbols and combining marks for F2.

### 11.2.9 — Disposition

All observations below apply to Windows x64, WSL x64 and macOS arm64.
For each function-name example append `void main() {}`. The exact UTF-8
inputs are in LEXICAL in the harness. No language change was approved or made.

| Finding and rule | Smallest checked input or review step | Expected and observed | Owner and decision |
| --- | --- | --- | --- |
| F1 — Implementation defect, [no initial digit](../../language/syntax.md#identifier-rules) | `void ٢a() {}` with U+0662 vs `void 2a() {}` | Both are digit-led. The compiler accepted the former and rejected the latter. | [lexer](../../../compiler/src/frontend/lexer.c#L10) accepts each high byte. [Module validation](../../../compiler/src/frontend/parser_names.c#L51) has a similar predicate. Reconcile both in a separate compatibility change. Only the function case ran. |
| F2 — Open design question, [identifier alphabet](../../language/syntax.md#identifier-rules) | `void ☃() {}` and `void á() {}` with U+0061 U+0301 | Unicode letters are expressly legal. Symbol starts and combining continuations have no explicit decision. Both emitted C. | Frontend and module validation. Decide character categories and normalization separately before tightening. Preserve Unicode paths independently. |
| F3 — Documentation drift, [V1 status](../../language/specification.md#status-and-conflict-register) | Compare the pending Phase 8 boundary note with [completed package extraction](../phase-10/phase-10-verification.md) and the installed stdlib/net/meo.toml | Current guidance should reflect package-owned APIs. The historical note still describes extraction as pending. | Specification guide. Marked the note as historical and linked the current package contract. |
| F4 — Intentional limitation, [numeric rules](../../language/types.md) | `int8 v_small = 1; int16 v_large = v_small;` inside main | Lossless-only wording can suggest widening. The explicit compatible-width rule rejects this assignment, as observed. | Type checking. Preserve explicit conversion and reject_integer_width_mismatch. No automatic widening proposal adopted. |

Carry forward the [11.1 repeated closure discrepancy](phase-11-baseline.md#closure-reproducer)
as a compiler-state defect for 11.4. It changes generated names across builds.
The capture lifetime tests did not establish a source-level semantic difference.
Use [section 17](../../history/legacy-roadmap.md#17-open-issues-and-approval-gates)
for design decisions. Keep these findings separate from file moves.

## Verification

At `55811e5` the [three matched candidate installations](phase-11-baseline.md#pairs)
passed sequentially. **88 observations per host** comprise seven emission-only
acceptances, 46 rejections with byte-preserved sentinel output and 35 counted
executions including three expected fatal arithmetic exits. Each host recorded
3,024 runtime allocation attempts in total and zero live bytes at every exit.
The ledger stores common acceptance, file-relative diagnostics, exit status,
SHA-256 of stripped program output and allocation counts once. Peak bytes
are ordered Windows, WSL, macOS and vary by host. Matching a recorded defect
does not imply conformance.

Run from the repository root with B from 11.1, a fresh OUT and the host Python.
On macOS copy both phase11 Python files and the JSON record or use a checkout.

```sh
python3 -B tests/harness/phase11_rules.py --base "$B" --record docs/design/phase-11-baseline.json --save "$OUT"
cd "$OUT"
"$B/linux1/sequence.exe" letter/main.meo narrow/main.meo
cmp first.c second.c
```

Use win1 or mac1 instead of linux1 for the retained compiler probe. In
PowerShell use python, invoke the executable with & and compare Get-FileHash
values. Saved final reports are in tiny/phase11/rules2 on Windows and
under B/rules2 on WSL and macOS. The compiler sequence accepted the Unicode
letter, rejected narrowing and accepted the original again. It generated
identical C, peaked at 16,384 bytes and balanced allocations on every return.

WSL Clang with `-g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all`,
`-lm -pthread` and `ASAN_OPTIONS=detect_leaks=1` passed construction_partial,
finally_jumps and generic_ownership_effects using their program.c files.
Clang warned about redundant comparison parentheses in finally_jumps.
macOS `leaks --atExit -- ./construction_partial/check.exe count` reported zero
leaks. No live TCP, stress suites, failure sweeps or aggregate async audit ran.
These results cover the sampled paths only. Rollback requires no compiler
or library change. Retain the [11.1 pairs](phase-11-baseline.md#rollback).
