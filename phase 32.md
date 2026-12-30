# Phase 32 — Language rule consistency and semantic enforcement

> **Status:** completed · **Authority:** approved work order · **Owner:** language and compiler

## Goal and scope

A program should have one answer to a Meo language question, regardless of
whether the user checks it in the editor, runs `meo check` or builds it.
First close the cases that produce an executable despite a violated rule.
Then align validation and remove contradictory guidance.

Follow the [V1 rule hierarchy](docs/language/specification.md#which-rule-governs)
and track progress in the [roadmap](docs/roadmap.md#phase-32--language-rule-consistency-and-semantic-enforcement).
Preserve the [Phase 31 guarantees](phase%2031.md), explicit ownership prefixes,
deterministic cleanup, public compiler API, native ABI and standard library
revision 70. This plan introduces no new syntax. All six resolutions below were approved.

## Baseline and original order of work

The post-Phase 31 review ran 50 small CLI projects on Windows x64 and then
WSL Linux x64. Both hosts agreed. Release and debug agreed in all 50.
The [case catalogue](#case-catalogue) preserves the programs, controls and
first diagnostics. This targeted selection does not estimate the frequency
of errors in real applications.

| Check | Both builds | Cases | Interpretation |
| --- | --- | ---: | --- |
| Accept | Accept | 18 | Includes five unexpected successes across three distinct problems |
| Accept | Reject | 14 | Some checks arrive late. Two interface patterns also appear to be wrongly rejected. |
| Reject | Accept | 1 | Optional static call assigned to a non-null integer |
| Reject | Reject | 17 | Includes intentional controls and possible over-rejections |

1. Start the project runner from 32.9 before changing behavior. Reproduce the
   baseline, keep each program isolated and attach a case number to each fix.
2. Prioritize 32.1 and 32.2. Start 32.3 with shared interfaces for control
   flow and expression typing so these fixes do not introduce a second checker.
3. Complete 32.3–32.5 using the shared checks. Work through the approved
   portions of 32.6 and 32.7 independently. Continue unaffected work while
   a specific rule is under review.
4. Update each rule with its implementation. Finish the cross-document
   review in 32.8 and the two-host verification in 32.9. Keep unresolved
   decisions visible at sign-off.

## Approved decisions and migration

The [project runner](tests/harness/phase32.py) indexes the
[regression programs](tests/fixtures/phase32.json) by case number.
The original 50 sources remain unchanged. Cases 51 onward are controls.

| Decision | Example and diagnostic | Migration and cases |
| --- | --- | --- |
| Record receives belong in top-level functions | A method evaluating `v_rx.tryReceive().status` uses a record inside a class. | Pass the endpoint to a [helper](docs/guides/class-migration.md#updating-class-code-for-phase-32). Return a scalar after checking status on the same result. Cases 12-14, 56-59, 79. |
| Static access requires a dot | `Calc?.get()` reports that static methods require `.`. | Use `Calc.get()`. Retain `??` only for a nullable return. Cases 15-22, 60-61, 77 and the imported helper. |
| Interface patterns use the compatibility of `is` | `case is Read w_read` binds a weak view. Unrelated concrete classes cannot match. | Test the dynamic type. Handle null or expiry separately. Cases 23-27, 62, 76, 80-82. |
| Module constants use checked conversion and enum identity | `(65).toChar4()` produces A. Invalid scalars and mismatched enum types are errors. | Use a local for runtime calls and nullable conversions. See the [operation table](docs/language/syntax.md#final-values). Cases 40-43, 66-69, 78, 87. |
| Closure creation depends on resolved captures | A queued task can capture an unrelated local. Capturing constructor `this` is illegal. | Pass an independent value. Initialize fields before reading them, including in copy fallbacks. Cases 06-07, 10-11, 54-55, 83-85. |
| Virtual effects are checked at the call | An unrestricted override may yield. An atomic call that can reach it reports that it may suspend. | Move the call outside the restricted context or use a non-suspending target. Cases 46-47 and [dispatch checks](tests/harness/phase31_atomic.py). |

**Correction to case 04.** Cases 01 and 04 declare the same invalid constructor.
Passing false at one call site cannot make the unassigned break path legal.
Both reject. Case 51 initializes the field before the break and prints 1.

## Implementation record

The work items below preserve the original problem descriptions. The
[current syntax](docs/language/syntax.md), [migration guide](docs/guides/class-migration.md)
and [regressions](tests/harness/phase32.py) describe the shipped behavior.

- [Final-field analysis](compiler/src/sema/sema_validation.c) uses the
  [shared exit paths](compiler/src/sema/sema_paths.c) after specialization.
  Assignment eligibility is checked before writes are resolved.
- [Pattern validation](compiler/src/sema/sema_switch.c) resolves coverage
  and checks duplicates before lowering. Refined type tests share the
  class and interface compatibility rule. An empty finalizer counts as a
  clause even though it contributes no executable statements.
- Endpoint validation checks the payload before a receive result can
  be used in a class. Existing database applications already receive
  records in top-level code. No package or wire format migration was needed.
- [Specialization](compiler/src/sema/sema_specialization.c) checks returns,
  throws, contextual numeric bounds and comparison operands. Static
  calls are checked in [lookup](compiler/src/symbols/sema_lookup.c).
  The [module evaluator](compiler/src/sema/sema_finals.c) folds checked
  character conversions and same-enum equality.
- The [editor test](tests/harness/lsp_protocol_tests.py) alternates
  invalid input and repairs in one session. The loop rejection fixture
  now includes its missing return so the intended nullable-read error
  remains observable.

## 32.1 Constructor final fields

**Cases 01–11.** The [final rules](docs/language/syntax.md#final-values)
require exactly one initialization on every successful constructor path.
[Current validation](compiler/src/sema/sema_validation.c) can count a write
after a switch break and miss a read inside a copy fallback.

- [x] Represent each reachable exit with its possible field states, unassigned
  or assigned. Reuse [control-flow paths](compiler/src/sema/sema_paths.c)
  and [exit rules](docs/language/control-flow.md). A break reaches its actual
  target without visiting later statements. Preserve labeled jumps,
  loop back edges, returns, exceptions and intervening finalizers.
- [x] Merge switch arms from one entry state. Include an unmatched path only
  when coverage is incomplete. Share the coverage result with 32.5. An
  exhaustive Boolean or enum switch should work without a redundant default.
- [x] Check reads in all evaluated subexpressions, including
  `Statement.copy_fallback` from the [statement parser](compiler/src/frontend/parser_statements.c).
  Preserve lazy execution. Cover nested arguments, field initializers,
  explicit base calls and every constructor overload.
- [x] Keep repeated writes illegal, including conditional assignment and
  paths that join assigned and unassigned states. Preserve existing restrictions
  on first writes in loops, protected bodies with catches and finalizers.

**Acceptance.** Cases 01–03 must reject construction instead of printing
`0`. Case 06 must diagnose the premature read just like 07. Case 04 rejects as explained above.
Cases 08, 09 and 51 must initialize successfully. Case 05 must still reject an early
return. Add a switch inside a loop, a break crossing cleanup, a throwing
constructor, duplicate writes and a generic specialization. Check that a
failed embedded replacement leaves the prior child intact. Coordinate the
task cases 10–11 with 32.7.

## 32.2 Records inside class methods

**Cases 12–14.** A method can currently read `v_read.value.v_id` and print
`42`, although binding that same payload to a record local or passing it
to a helper is rejected. The [receive layout](compiler/src/frontend/parser_types.c)
stores the payload type separately from ordinary record metadata.

- [x] Trace the payload through [type capability checks](compiler/src/sema/sema_capabilities.c)
  and [discovery](compiler/src/sema/sema_specialization.c). Distinguish
  `Sender<Row>` and `Receiver<Row>` handles from a materialized
  `ReceiveResult<Row>`. Apply the approved rule at the first prohibited use.
- [x] Check both `receive()` and `tryReceive()`, explicit locals, chained
  access, arguments and implicit temporaries. Cover instance and static
  methods, constructors, field initializers and specialized generic bodies.
- [x] Preserve the requirement to test the same result's
  `ChannelStatus.Received` before accessing its value. Keep scalar receives
  legal. Keep nested record collections and object references out of the
  opposite representation under the [boundary rules](docs/language/syntax.md#boundary-records).
- [x] Inventory applications, packages and standard library call sites.
  For affected code, receive and validate in a top-level helper, then return
  a scalar or update a caller-owned object. Avoid changing the wire format.

**Acceptance.** Under the approved rule, all three method cases reject.
A top-level helper using the same message must deliver `42` in both profiles.
Test a status-only method according to the decision, an empty channel,
a closed channel and a nested payload. Extend the [class and record suite](tests/harness/struct_data_tests.py).

## 32.3 One semantic decision across compiler commands

**Cases 15–35.** The [compiler pipeline](compiler/src/core/compiler.c)
can finish a diagnostic request before C lowering. Move Meo validity
decisions into shared semantic analysis. Keep C header validation,
linking, packaging and execution errors at their existing stages.

| Area | Current evidence | Required change |
| --- | --- | --- |
| Control exits | [Jump lowering](compiler/src/lowering/emit_c_statement_jumps.c) and [function lowering](compiler/src/lowering/emit_c_functions.c) | Resolve break and continue targets, catch scope, thrown type and every reachable normal function exit during analysis. |
| Literals and operators | [Operators](compiler/src/lowering/emit_c_operators.c) and [expression lowering](compiler/src/lowering/emit_c_expressions.c) | Validate contextual literal ranges, signed minimums, floating overflow and comparison operand types before lowering. Preserve checked runtime arithmetic. |
| Member access | [Expression typing](compiler/src/sema/sema_expressions.c) and [method lowering](compiler/src/lowering/emit_c_methods.c) | Resolve receiver kind, optional access and result nullability once. Complete in 32.4. |
| Patterns | [Switch lowering](compiler/src/lowering/emit_c_switch.c) | Share pattern compatibility, normalized labels, coverage and exit information with flow analysis. Complete in 32.5. |

- [x] Record facts on the concrete specialization or in invocation-scoped
  analysis state. Avoid retaining transient bindings across compilations.
  Lowering should consume validated decisions and keep internal consistency checks.
- [x] Preserve source order and the first real failure. Check diagnostic
  location and message across project and source checks, release and debug
  builds and applicable raw compiler paths. Verify editor diagnostics clear
  after a correction in the same analysis session.
- [x] Add neighboring valid cases for every failure, including `-128` as
  `int8`, legal Boolean equality, a legal rethrow, nested labeled loops and
  a function whose remaining path throws.

**Acceptance.** All 15 original check/build disagreements have a single
approved outcome. Cases 28–35 reject during checking. The checker must
continue to work without emitting C or launching Clang.

## 32.4 Static calls and optional access

**Cases 15–22.** Currently `int64 v_n = Calc?.get();` fails checking and
builds successfully. Adding `?? 0` reverses the outcome.

- [x] Resolve static and instance members before assigning optional result
  types. Use one rule for fields, direct calls and method references in
  [member lookup](compiler/src/symbols/sema_lookup.c).
- [x] Under the approved policy, reject the optional operator on a
  static member and suggest `.`. Never silently discard an operator or
  rewrite a fallback expression.
- [x] Cover imported types, inherited and generic static methods, aliases,
  nullable return types and calls returning void. Preserve the ordinary
  weak receiver's argument skipping and revalidation across suspension.

**Acceptance.** With the approved rule, cases 15–18 and 21–22 reject at
the static access. Case 19 prints `7`. Case 20 rejects the unnecessary
fallback on a non-null result. A genuinely nullable static result still
allows a fallback.

## 32.5 Switch patterns and exception handling

**Cases 23–27 and 36–39.** The current switch check only compares base
class chains. The parser also represents an empty finalizer like an absent one.

- [x] Use the same class and interface compatibility rules as `is`.
  Verify both directions of an implementing class and its interface,
  inherited implementations, unrelated concrete classes, generic
  specializations, null and expired subjects. Keep pattern bindings weak.
- [x] Evaluate the subject once. Normalize case constants to the subject's
  type before detecting duplicates such as `0` and `-0`. Preserve source
  order, separate arm scopes and the no-fallthrough rule.
- [x] Share coverage between statement and expression switches. Preserve
  the different exhaustiveness requirements for enumerations, nullable
  enumerations, flags, Boolean expressions and ordinary statement switches.
  Feed this information back into 32.1 and 32.3.
- [x] In the parser, distinguish a missing `finally` clause from a present
  clause with no statements. Accept empty blocks consistently with
  `catch {}`. Continue rejecting a bare `try` without either clause.
  Check normal exit, exception propagation and cleanup order.

**Acceptance.** With interface matches enabled, cases 23–25 print `42`.
Cases 26–27 reject during checking. Cases 36–39 accept. An empty finalizer
must neither swallow a thrown exception nor skip mandatory owner cleanup.

## 32.6 Module final expressions

**Cases 40–43.** Compare [module evaluation](compiler/src/sema/sema_finals.c)
with [numeric conversions](docs/language/syntax.md#numeric-conversions)
and the existing [final regression suite](tests/harness/final_tests.py).

- [x] Publish an operation table for module finals, local finals and
  ordinary expressions. Distinguish checked conversions, nullable
  conversions, comparisons and arbitrary user calls.
- [x] For each approved operation, share type eligibility, range and
  constant-value rules. Preserve enum identity. Test Unicode scalar
  boundaries, surrogate values, negative inputs, different enum types,
  aliases and imported members.
- [x] Compare folded and runtime results across both build profiles. Keep
  cycles, invalid conversions and unsupported expressions diagnostic at
  the original source. Preserve lazy initialization of class static finals.

**Acceptance.** Under the approved extension, both character conversions
print `A` and both enum comparisons print `true`. If a narrower subset is
chosen, document each exclusion and test its specific diagnostic. Do not
silently evaluate a module initializer at runtime.

## 32.7 Constructor captures and virtual effects

**Cases 10–11 and 46–47.** Keep the [construction contract](docs/language/ownership.md#construction-cd)
and distinguish queuing a task from suspending its creator.

- [x] Determine whether a closure actually refers to the incomplete receiver
  using resolved captures. Check nested closures and implicit references.
  Preserve checks on early field reads and illegal escapes of `this`.
- [x] Compare a capture-free task before and after assignment with a task
  that captures an unrelated local. Add negative controls for receiver
  exposure, direct suspension, helper suspension and isolate creation.
- [x] Reconcile [class effect contracts](docs/language/classes-and-modules.md)
  with [dispatch analysis](compiler/src/effects/sema_effects.c). Separate
  an inferred implementation effect from a declared contract. Test exact
  receivers, dynamic dispatch, interfaces, generic methods and callbacks
  in ordinary code, constructors, atomic blocks and finalizers.

**Acceptance.** Under the approved policy both task orders print `1`.
An unrestricted yielding override runs normally in case 46 and rejects in
the atomic context in 47. A restricted call with a possible suspending
target stays prohibited. Rerun the [Phase 31 constructor and cleanup tests](tests/harness/phase31_atomic.py).

## 32.8 Documentation and migration

**Cases 44–50 and all decisions above.**

- [x] Reconcile the [overload rule](docs/language/syntax.md#function-overloads-and-named-parameters)
  with ordinary and generic declarations sharing a name and arity.
  Specify ordinary selection without explicit type arguments and explicit
  generic selection. Preserve rejection of duplicate ordinary declarations.
- [x] Correct the [functions and closures guide](docs/language/functions-and-closures.md).
  Remove unsupported claims about inferred `var`, `strong var`, `weak var`,
  `readonly`, ternary expressions and `do while`. Test the additional
  spellings that were absent from the original 50. Explain explicit types,
  ownership prefixes, `final`, ordinary branches and `while`. Preserve the
  distinction between single assignment and deep immutability.
- [x] Update the [capability tables](docs/language/type-capabilities.md),
  [class migration guide](docs/guides/class-migration.md), concurrency,
  control-flow and syntax pages together. Identify legal equivalents for
  every formerly accepted program that now rejects. Keep historical records unchanged.
- [x] Record the decision, example, diagnostic and regression link for each
  disputed rule. Mark unimplemented proposals explicitly. Update the roadmap
  only when each group's acceptance criteria have passed.

**Acceptance.** Case 44 prints `1` then `5`. Case 45 rejects. Cases 48–50
remain unsupported. Every example presented as current syntax compiles
with its stated imports and surrounding declarations.

## 32.9 Regression suite and sign-off

### Project runner

- [x] Add `tests/harness/phase32.py` and focused groups for finals, records,
  command consistency, static calls, switches, constant evaluation, effects
  and documented syntax. Register the offline suite in the
  [test inventory](tests/test_inventory.json) and [verification guide](docs/guides/verification.md).
  Keep a small representative subset in the quick tier.
- [x] Use `meo create cli sample` for each independent project. Start each
  rejection test from working release and debug builds. Replace only the
  test source, compare the first source path, line, span where available
  and diagnostic across commands, then recheck the bytes and output of
  both prior images using the [rollback helper](tests/harness/phase30_rollback.py).
  Repair the source and verify recovery.
- [x] For accepted cases run `meo check`, `meo build`, `meo run`,
  `meo build --debug` and the debug executable. Assert output and exit
  status. Exercise the same input through the [check command](tests/harness/check_command_tests.py)
  and [language server](tests/harness/lsp_protocol_tests.py) where applicable.
  Add direct compiler probes for diagnostic recovery, concrete and generic
  instances, imported code and reused analysis contexts.
- [x] Require zero live tracked allocations on success, rejection, throws,
  cancellation and injected failures. Exercise both single and persistent
  allocation denial with retry. Check native releases separately. Keep
  approval decisions out of expected-output updates until resolved.

### Verification sequence

Run Windows x64 first, then a fresh WSL Linux x64 build of the same source.
Serialize builds and tests, preserve the package guard and stop on an alarm.
Use the [installation guide](docs/guides/installation.md), including the
bundled Linux toolchain for package inspection. Start with the quick tier
and repeat it on the final build. Run the following commands on each host
with the matching executable and Clang paths. The Phase 30 suite also includes the final and installed-package tests.

```sh
python -B tests/harness/run_quick.py --compiler dist/meo.exe --cc dist/llvm/bin/clang.exe
python -B tests/harness/final_tests.py --compiler dist/meo.exe
python -B tests/harness/phase32.py --compiler dist/meo.exe
python -B tests/harness/phase30_12.py --compiler dist/meo.exe
python -B tests/harness/phase31.py --compiler dist/meo.exe
python -B tests/harness/check_architecture.py
python -B scripts/check_docs.py
```

**Completion criteria.** Account for all 50 original cases and the added
controls. Require no unexplained differences between semantic checking and
builds, no release/debug differences, no lost published images and zero
tracked storage after cleanup. Record passes, failures, skips, unsupported
checks and sanitizer limits separately. Retain the Linux ASan caveat for
`makecontext` and `swapcontext`. Exclude stress, live TCP and the 10.10
rerun unless explicitly requested. Any unresolved language choice keeps
the affected item open.

### Verification results

Windows x64 completed first. A fresh source snapshot then built and ran
under WSL Linux x64 with a locally packaged Clang and LLD toolchain.
Both used revision 70. The public compiler API and native ABI are unchanged.

| Offline check | Windows x64 | WSL Linux x64 |
| --- | --- | --- |
| Quick tier including six Phase 32 controls and editor recovery | Pass | Pass |
| Final values and installed packages | Pass | Pass |
| Phase 32 matrix and imported helper | 88 passed | 88 passed |
| Phase 30 groups | 15 passed | 15 passed |
| Phase 31 groups | 6 passed | 6 passed |
| Architecture and documentation | Pass | Pass |

The [fixture set](tests/fixtures/phase32.json) retains 50 original cases
and adds 38 controls. Both hosts accepted 37 and rejected 51. The original
successes are 08-11, 19, 23-25, 36-44 and 46. All other original cases
reject, including 04. All 15 original check/build disagreements are
resolved. There were no release/debug disagreements. The runner uses one
fresh CLI project per invocation, restores its known-good source, checks
both published images and runs the repaired program. Selected cases also
compare single-file diagnostics with raw C emission.

The Phase 32 runtime probe reported 13 allocation attempts and zero final
tracked bytes on both hosts. Single and persistent failure sweeps and
retry passed. Compiler arena cleanup passed after diagnostics and 149
injected allocation failures per host. The companion suites checked
cancellation, exceptional exits, native release counts and channel cleanup.

- **Failed** No outstanding failures in the scheduled groups.
- **Skipped** Stress, live TCP and the 10.10 rerun were outside the work order.
  macOS was outside this two-host verification.
- **Unsupported coverage** Linux ASan reports partial support for
  `makecontext` and `swapcontext`. The independent allocation and native
  release checks remain necessary.

## Case catalogue

These are **observations before Phase 32**, not the desired outcomes.
Each case replaces `sample/src/sample/main.meo` in a fresh CLI project.
Prepend the following two lines to every fragment to reproduce diagnostic
line numbers. The result shown applies to both hosts and both build profiles.
Commas between printed values represent separate output lines.

```meo
module sample;
import std.console { print };
```

### Constructor initialization

<details>
<summary>01. Conditional break before assignment</summary>

```meo
class Ticket {
    final int64 v_id;
    constructor(int64 v_value, bool v_skip) {
        switch (v_value) {
            case 1: if (v_skip) { break; } this.v_id = 1;
            default: this.v_id = 2;
        }
    }
}
void main() { Ticket s_t = new Ticket(1, true); print(s_t.v_id); }
```

```text
Check    accept
Build    accept
Output   0
```

</details>

<details>
<summary>02. Unconditional break before assignment</summary>

```meo
class Ticket {
    final int64 v_id;
    constructor(int64 v_value, bool v_skip) {
        switch (v_value) {
            case 1: break; this.v_id = 1;
            default: this.v_id = 2;
        }
    }
}
void main() { Ticket s_t = new Ticket(1, true); print(s_t.v_id); }
```

```text
Check    accept
Build    accept
Output   0
```

</details>

<details>
<summary>03. Generic constructor with the same break</summary>

```meo
class Ticket<T : value> { final T v_id; constructor(T v_arg, bool v_skip) { switch (v_skip) { case true: break; this.v_id = v_arg; default: this.v_id = v_arg; } } } void main() { Ticket<int64> s_t = new Ticket<int64>(7,true); print(s_t.v_id); }
```

```text
Check    accept
Build    accept
Output   0
```

</details>

<details>
<summary>04. Ordinary case with the assignment reached</summary>

```meo
class Ticket {
    final int64 v_id;
    constructor(int64 v_value, bool v_skip) {
        switch (v_value) {
            case 1: if (v_skip) { break; } this.v_id = 1;
            default: this.v_id = 2;
        }
    }
}
void main() { Ticket s_t = new Ticket(1, false); print(s_t.v_id); }
```

```text
Check    accept
Build    accept
Output   1
```

</details>

<details>
<summary>05. Early return before the assignment</summary>

```meo
class Ticket {
    final int64 v_id;
    constructor(int64 v_value, bool v_skip) {
        switch (v_value) {
            case 1: if (v_skip) { return; } this.v_id = 1;
            default: this.v_id = 2;
        }
    }
}
void main() { Ticket s_t = new Ticket(1, true); print(s_t.v_id); }
```

```text
Check    reject at line 7: constructor returns before initializing final 'v_id'
Build    reject at line 7: constructor returns before initializing final 'v_id'
```

</details>

<details>
<summary>06. Read from a copy fallback before initialization</summary>

```meo
class Box { int64 v_n; constructor(int64 v_n) { this.v_n = v_n; } }
class Ticket { final int64 v_id; int64 v_seen;
    constructor() {
        Box w_missing;
        Box s_copy = new Box.copy(w_missing) ?? new Box(this.v_id);
        this.v_seen = s_copy.v_n;
        this.v_id = 7;
    }
}
void main() { Ticket s_t = new Ticket(); print(s_t.v_seen); print(s_t.v_id); }
```

```text
Check    accept
Build    accept
Output   0,7
```

</details>

<details>
<summary>07. Direct read before initialization</summary>

```meo
class Box { int64 v_n; constructor(int64 v_n) { this.v_n = v_n; } }
class Ticket { final int64 v_id; int64 v_seen;
    constructor() {
        Box w_missing;
        Box s_copy = new Box(this.v_id);
        this.v_seen = s_copy.v_n;
        this.v_id = 7;
    }
}
void main() { Ticket s_t = new Ticket(); print(s_t.v_seen); print(s_t.v_id); }
```

```text
Check    reject at line 7: read before initialization of final 'v_id'
Build    reject at line 7: read before initialization of final 'v_id'
```

</details>

<details>
<summary>08. Both Boolean cases assign the field</summary>

```meo
class Ticket {
    final int64 v_id;
    constructor(int64 v_value, bool v_skip) {
        switch (v_skip) {
            case true: this.v_id = 1;
            case false: this.v_id = 2;
        }
    }
}
void main() { Ticket s_t = new Ticket(1, true); print(s_t.v_id); }
```

```text
Check    reject at line 4: constructor must initialize final 'v_id' on every successful path
Build    reject at line 4: constructor must initialize final 'v_id' on every successful path
```

</details>

<details>
<summary>09. A default arm replaces the false case</summary>

```meo
class Ticket {
    final int64 v_id;
    constructor(int64 v_value, bool v_skip) {
        switch (v_skip) {
            case true: this.v_id = 1;
            default: this.v_id = 2;
        }
    }
}
void main() { Ticket s_t = new Ticket(1, true); print(s_t.v_id); }
```

```text
Check    accept
Build    accept
Output   1
```

</details>

<details>
<summary>10. Capture-free task before the final assignment</summary>

```meo
class Ticket { final int64 v_id; constructor() { Task<void> s_job = async {}; this.v_id = 1; } } void main() { Ticket s_t = new Ticket(); print(s_t.v_id); }
```

```text
Check    reject at line 3: initialize final 'v_id' before exposing this
Build    reject at line 3: initialize final 'v_id' before exposing this
```

</details>

<details>
<summary>11. Task after the final assignment</summary>

```meo
class Ticket { final int64 v_id; constructor() { this.v_id = 1; Task<void> s_job = async {}; } } void main() { Ticket s_t = new Ticket(); print(s_t.v_id); }
```

```text
Check    accept
Build    accept
Output   1
```

</details>

### Classes and channel records

<details>
<summary>12. Read a scalar through the received payload</summary>

```meo
record Row { int64 v_id; }
class Reader { static int64 read(Receiver<Row> v_rx) {
    ReceiveResult<Row> v_read = v_rx.tryReceive();
    if (v_read.status == ChannelStatus.Received) { return v_read.value.v_id; }
    return 0;
} }
void main() {
    Channel<Row> s_q = new Channel<Row>(1, 4096);
    Sender<Row> v_tx = s_q.sender();
    v_tx.trySend(Row(42)); print(Reader.read(s_q.receiver()));
}
```

```text
Check    accept
Build    accept
Output   42
```

</details>

<details>
<summary>13. Bind the received record to a local first</summary>

```meo
record Row { int64 v_id; }
class Reader { static int64 read(Receiver<Row> v_rx) {
    ReceiveResult<Row> v_read = v_rx.tryReceive();
    if (v_read.status == ChannelStatus.Received) { Row v_copy = v_read.value; return v_copy.v_id; }
    return 0;
} }
void main() {
    Channel<Row> s_q = new Channel<Row>(1, 4096);
    Sender<Row> v_tx = s_q.sender();
    v_tx.trySend(Row(42)); print(Reader.read(s_q.receiver()));
}
```

```text
Check    reject at line 6: record 'Row' cannot be used inside a class. Use a top-level function
Build    reject at line 6: record 'Row' cannot be used inside a class. Use a top-level function
```

</details>

<details>
<summary>14. Pass the payload to a helper from the method</summary>

```meo
record Row { int64 v_id; }
int64 readID(Row v_row) { return v_row.v_id; } class Reader { static int64 read(Receiver<Row> v_rx) {
    ReceiveResult<Row> v_read = v_rx.tryReceive();
    if (v_read.status == ChannelStatus.Received) { return readID(v_read.value); }
    return 0;
} }
void main() {
    Channel<Row> s_q = new Channel<Row>(1, 4096);
    Sender<Row> v_tx = s_q.sender();
    v_tx.trySend(Row(42)); print(Reader.read(s_q.receiver()));
}
```

```text
Check    reject at line 6: record 'Row' cannot be used inside a class. Use a top-level function
Build    reject at line 6: record 'Row' cannot be used inside a class. Use a top-level function
```

</details>

### Optional static calls

<details>
<summary>15. Assign to a non-null integer</summary>

```meo
class Calc { static int64 get() { return 7; } } void main(){ int64 v_n = Calc?.get(); print(v_n); }
```

```text
Check    reject at line 3: expected non-null int64, got nullable int64
Build    accept
Output   7
```

</details>

<details>
<summary>16. Apply a fallback to the result</summary>

```meo
class Calc { static int64 get() { return 7; } } void main(){ int64 v_n = Calc?.get() ?? 0; print(v_n); }
```

```text
Check    accept
Build    reject at line 3: '??' requires a nullable value on the left
```

</details>

<details>
<summary>17. Assign to a nullable integer</summary>

```meo
class Calc { static int64 get() { return 7; } } void main(){ int64? v_n = Calc?.get(); print(v_n ?? 0); }
```

```text
Check    accept
Build    accept
Output   7
```

</details>

<details>
<summary>18. Print the direct result</summary>

```meo
class Calc { static int64 get() { return 7; } } void main(){ print(Calc?.get()); }
```

```text
Check    accept
Build    accept
Output   7
```

</details>

<details>
<summary>19. Call with an ordinary dot</summary>

```meo
class Calc { static int64 get() { return 7; } } void main(){ int64 v_n = Calc.get(); print(v_n); }
```

```text
Check    accept
Build    accept
Output   7
```

</details>

<details>
<summary>20. Apply a fallback to an ordinary static call</summary>

```meo
class Calc { static int64 get() { return 7; } } void main(){ int64 v_n = Calc.get() ?? 0; print(v_n); }
```

```text
Check    accept
Build    reject at line 3: '??' requires a nullable value on the left
```

</details>

<details>
<summary>21. Use optional access to obtain a static method reference</summary>

```meo
alias Read = int64 Function(); class Calc { static int64 get() { return 7; } } void main(){ Read v_fn = Calc?.get; print(v_fn()); }
```

```text
Check    reject at line 3: static method references require '.'
Build    reject at line 3: static method references require '.'
```

</details>

<details>
<summary>22. Use optional access on a static field</summary>

```meo
class Calc { static int64 v_count = 3; } void main(){ print(Calc?.v_count); }
```

```text
Check    reject at line 3: static properties use '.'
Build    reject at line 3: static properties use '.'
```

</details>

### Type patterns and switch coverage

<details>
<summary>23. Match a class against its interface</summary>

```meo
interface Read { int64 read(); } class Item implements Read { int64 read() { return 42; } } void main() { Item s_item = new Item(); Item w_item = s_item; switch (w_item) { case is Read w_read: print(w_read?.read() ?? 0); default: print(0); } }
```

```text
Check    accept
Build    reject at line 3: type pattern 'Read' cannot match 'Item'
```

</details>

<details>
<summary>24. Match an interface against its implementation</summary>

```meo
interface Read { int64 read(); } class Item implements Read { int64 read() { return 42; } } void main() { Item s_item = new Item(); Read w_item = s_item; switch (w_item) { case is Item w_read: print(w_read?.read() ?? 0); default: print(0); } }
```

```text
Check    accept
Build    reject at line 3: type pattern 'Item' cannot match 'Read'
```

</details>

<details>
<summary>25. Check the same interface using if</summary>

```meo
interface Read { int64 read(); } class Item implements Read { int64 read() { return 42; } } void main() { Item s_item = new Item(); Item w_item = s_item; if (w_item is Read) { print(42); } }
```

```text
Check    accept
Build    accept
Output   42
```

</details>

<details>
<summary>26. Missing enum case</summary>

```meo
enum Mode { A, B } void main() { Mode v_mode = Mode.A; switch (v_mode) { case Mode.A: return; } }
```

```text
Check    accept
Build    reject at line 3: non-exhaustive switch statement for enum 'Mode'
```

</details>

<details>
<summary>27. Duplicate numeric switch label</summary>

```meo
void main() { switch (1) { case 0: break; case -0: break; } }
```

```text
Check    accept
Build    reject at line 3: duplicate switch pattern
```

</details>

### Control flow and operand checks

<details>
<summary>28. Break outside a loop or switch</summary>

```meo
void main() { break; }
```

```text
Check    accept
Build    reject at line 3: 'break' requires an enclosing loop or switch
```

</details>

<details>
<summary>29. Rethrow outside a catch</summary>

```meo
void main(){ rethrow; }
```

```text
Check    accept
Build    reject at line 3: rethrow is only permitted inside a catch clause
```

</details>

<details>
<summary>30. Throw an integer</summary>

```meo
void main() { throw 7; }
```

```text
Check    accept
Build    reject at line 3: throw requires an exception value
```

</details>

<details>
<summary>31. Missing return on one path</summary>

```meo
int64 choose(bool v_b) { if (v_b) { return 1; } } void main() { print(choose(false)); }
```

```text
Check    accept
Build    reject at line 3: function 'choose' must return int64
```

</details>

<details>
<summary>32. Order Boolean operands</summary>

```meo
void main() { print(true < false); }
```

```text
Check    accept
Build    reject at line 3: operator '<' cannot compare bool
```

</details>

<details>
<summary>33. Compare two weak references directly</summary>

```meo
class Item {} void main() { Item s_a = new Item(); Item w_a = s_a; Item w_b = s_a; print(w_a == w_b); }
```

```text
Check    accept
Build    reject at line 3: operator '==' cannot compare weak reference
```

</details>

<details>
<summary>34. Negative integer outside int8 range</summary>

```meo
void main() { int8 v_n = -129; print(v_n); }
```

```text
Check    accept
Build    reject at line 3: int8 literal is out of range
```

</details>

<details>
<summary>35. Literal outside float32 range</summary>

```meo
void main() { float32 v_n = 1e100; print(v_n); }
```

```text
Check    accept
Build    reject at line 3: float32 literal is out of range
```

</details>

<details>
<summary>36. Nonempty try with an empty finally</summary>

```meo
void main() { try {print(1);} finally {} }
```

```text
Check    reject at line 3: try requires at least one catch or finally block
Build    reject at line 3: try requires at least one catch or finally block
```

</details>

<details>
<summary>37. Empty try with an empty finally</summary>

```meo
void main() { try {} finally {} print(1); }
```

```text
Check    reject at line 3: try requires at least one catch or finally block
Build    reject at line 3: try requires at least one catch or finally block
```

</details>

<details>
<summary>38. A statement inside finally</summary>

```meo
void main() { try {} finally { int64 v_x = 0; } print(1); }
```

```text
Check    accept
Build    accept
Output   1
```

</details>

<details>
<summary>39. An empty catch</summary>

```meo
exception Oops {} void main(){ try { print(1); } catch(Oops v_e) {} }
```

```text
Check    accept
Build    accept
Output   1
```

</details>

### Module expressions

<details>
<summary>40. Character conversion at module scope</summary>

```meo
final char4 v_a = (65).toChar4(); void main() {print(v_a);}
```

```text
Check    reject at line 3: expected a checked numeric final conversion
Build    reject at line 3: expected a checked numeric final conversion
```

</details>

<details>
<summary>41. Character conversion in a function</summary>

```meo
void main() {final char4 v_a = (65).toChar4(); print(v_a);}
```

```text
Check    accept
Build    accept
Output   A
```

</details>

<details>
<summary>42. Enum equality at module scope</summary>

```meo
enum Mode { A, B } final bool v_same = Mode.A == Mode.A; void main() {print(v_same);}
```

```text
Check    reject at line 3: module final requires a compile-time expression
Build    reject at line 3: module final requires a compile-time expression
```

</details>

<details>
<summary>43. Enum equality in a function</summary>

```meo
enum Mode { A, B } void main() {final bool v_same = Mode.A == Mode.A; print(v_same);}
```

```text
Check    accept
Build    accept
Output   true
```

</details>

### Overloads, effects and syntax

<details>
<summary>44. Ordinary and generic functions sharing name and arity</summary>

```meo
int64 pick(int64 v_n) {return 1;} T pick<T : value>(T v_n) {return v_n;} void main(){print(pick(5));print(pick<int64>(5));}
```

```text
Check    accept
Build    accept
Output   1,5
```

</details>

<details>
<summary>45. Two ordinary functions sharing name and arity</summary>

```meo
int64 pick(int64 v_n) { return 1; } int64 pick(bool v_flag) { return 2; } void main() { print(pick(5)); }
```

```text
Check    reject at line 3: duplicate function 'pick' with 1 parameters
Build    reject at line 3: duplicate function 'pick' with 1 parameters
```

</details>

<details>
<summary>46. Ordinary call to an override that yields</summary>

```meo
class Worker { virtual void finish() {} } class Delayed extends Worker { override void finish() { yield(); } } void main() { Delayed s_job = new Delayed(); s_job.finish(); print(2); }
```

```text
Check    accept
Build    accept
Output   2
```

</details>

<details>
<summary>47. Call the override inside atomic</summary>

```meo
class Worker { virtual void finish() {} } class Delayed extends Worker { override void finish() { yield(); } } void main() { Delayed s_job = new Delayed(); atomic { s_job.finish(); } print(2); }
```

```text
Check    reject at line 3: call to 'finish' may suspend via 'yield' and is not allowed in atomic blocks
Build    reject at line 3: call to 'finish' may suspend via 'yield' and is not allowed in atomic blocks
```

</details>

<details>
<summary>48. Inferred local declaration</summary>

```meo
void main() { var v_a = 1; print(v_a); }
```

```text
Check    reject at line 3: unknown value type 'var'
Build    reject at line 3: unknown value type 'var'
```

</details>

<details>
<summary>49. Conditional operator</summary>

```meo
void main() {int64 v_a = true ? 1 : 2; print(v_a); }
```

```text
Check    reject at line 3: expected ';', got '?'
Build    reject at line 3: expected ';', got '?'
```

</details>

<details>
<summary>50. Post-test loop</summary>

```meo
void main() {do { print(1); } while (false);}
```

```text
Check    reject at line 3: expected ';', got '{'
Build    reject at line 3: expected ';', got '{'
```

</details>
