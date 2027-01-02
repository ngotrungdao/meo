# Phase 52 — Bit shifts, integer masks and octal literals

**Status** — Implemented and verified on Windows x64, Linux x64 and experimental macOS arm64.
The [Phase 51 baseline](phase-51.md#verification-record) precedes this change.
Apply the [rule hierarchy](../docs/language/principles.md#which-rule-governs).

## Decisions before implementation

D1 through D6 were approved. The handbook and acceptance cases were updated before compiler work.

| ID | Question | Contract or proposal |
| --- | --- | --- |
| D1 | Which types support masks? | Approved. Extend binary `&`, `\|`, `^` and unary `~` to all eight fixed-width integer types. Require a common exact type for typed binary operands. Preserve same-type flags and disallow shifts on flags. |
| D2 | What bits survive a shift? | Approved. Keep the left operand's width and type. Discard outgoing bits on both signed and unsigned left shifts. Fill unsigned right shifts with zero, signed right shifts with the sign bit. Shifting uint8 128 left once gives 0. Shifting int8 64 left once gives −128. |
| D3 | What counts are legal? | Approved. Any of the eight integer types, independently typed. Require zero through width minus one. Reject out-of-range constant counts during checking and fault with cleanup for out-of-range dynamic counts. No masking or implicit narrowing. D6 addresses skipped paths. |
| D4 | Syntax, precedence and octal case | Approved. Contiguous `<<` and `>>`, left associative, after addition and before comparison in descending precedence. Accept `0o` and `0O`, existing digit separators, decimal leading zeros. No `>>>`, compound assignments or overloading. |
| D5 | Do member initializers admit expressions? | Approved. Keep enum and flags initializers literal-only, including octal. Preserve automatic flag numbering. |
| D6 | Do constant count errors apply on skipped paths? | Approved. Reject invalid constant shift counts during compilation even in unreachable or short-circuited code. Never evaluate dynamic operands on a skipped path. |

These decisions apply to source expressions and module finals. No changes to general
arithmetic overflow, conversions, ownership, weak expiry, ABI, external C
grammar, string parsing APIs or debugger expression privileges.

### D1 — Manipulating individual bits

For a uint32 color `0xFF8000`, shifting right eight places gives `0xFF80`.
The red byte is still there. AND with `0xFF` retains only the low eight
bits and gives `0x80`, the green channel. OR combines channels. XOR toggles
chosen bits. Complement flips every bit of an integer at its own width.
For flags, complement flips only declared bits. Prefix `&owner` remains
a weak projection. This change adds no implicit integer-to-flags conversion.

### D6 — Checking versus executing

Check constant counts before reachability pruning in both debug and release.
Reject `false && ((1 << 64) == 0)` and an `if (false)` body containing
`x << 8` when `x` is a uint8. Require the same diagnostic from CLI and LSP.
For a count obtained from a function parameter, short-circuiting always
skips evaluation and the runtime guard. When the shift is reached, an
invalid dynamic count always faults with cleanup.

## Audit and reproduction

Audited checkout `82c98ed1` and ran two disposable `meo create cli audit`
projects using the extracted Phase 51 Linux compiler under WSL. No compiler
or distribution changes. These are baseline observations, not Phase 52 passes.

| Case | Observed result |
| --- | --- |
| Typed `uint8` with each mask operator, `uint64` AND, `~1`, Boolean AND, ordinary enum OR | Rejected as requiring flags. Adding shifts alone cannot support integer RGB packing. |
| Module `final uint8 x = 1 \| 2;` | Rejected as not a compile-time expression. Ordinary code reports a different restriction. |
| Sparse flags with values 1 and 8 | Runtime and module-final complement of the first yielded the second. Their union equaled `F.all`. Preserve the declared-bit mask. |
| `F.A & F.B == F.A` | Diagnosed a Boolean operand. Equality binds more tightly than AND. Document `(bits & mask) == mask`. |
| Generic mask function bounded by `integer` | Uncalled body passed check. Instantiating it with integers failed. Test concrete calls, not just declarations. |
| Both shifts and `0o755` | Explicitly rejected. Nested `List<embed List<int64>>` compiled. |
| `0755`, `0_755`, `0xFF`, `0b10` | Printed 755, 755, 255 and 2. Untyped maximum hex magnitude failed int64 defaulting. A uint64 destination printed 18446744073709551615. |
| `flags F { A = 1 + 0 }` | Rejected. The member grammar accepts literals, not arbitrary expressions. |
| Old `F? xValue` in the flags rejection harness | Rejected at the removed nullable type before complement checking. Separate migration coverage from a real unresolved guarded operand. |

### Risks found in the Phase 51 baseline

* [The classifier](../compiler/src/symbols/sema_lookup.c) uses
  `strchr("=!<>", *operator)`. Both shifts would be classified as comparisons.
  This affects expression hints, effect analysis, destination checking,
  module finals and C emission. Exact operator identities are a prerequisite.
* [Binary discovery](../compiler/src/sema/sema_destinations.c) takes a hint
  from either side and checks the right side against the left type.
  [Expression hints](../compiler/src/sema/sema_expressions.c) and
  [program analysis](../compiler/src/effects/sema_program.c) also consult
  the right operand. A shift count must never determine result width.
* Binary masks call `require_flags` in destination analysis, unary complement
  does so in [specialization](../compiler/src/sema/sema_specialization.c)
  and [C lowering](../compiler/src/lowering/emit_c_operators.c) checks again.
  [Module finals](../compiler/src/sema/sema_finals.c) have their own operator
  list and mask implementation. The C arithmetic fallback selects modulo
  for an unrecognized integer operation. Eliminate that default.
* [The literal scanner](../compiler/src/frontend/lexer.c) chooses hex or
  binary twice, in `scan_literal` and `number_text`. The editor separately
  spells numeric prefixes. The lexer preserves raw ranges but supplies
  normalized decimal magnitudes to consumers. Never pass a source spelling
  such as `0755` through to a C integer literal.
* [The expression parser](../compiler/src/frontend/parser_expressions.c)
  detects the second angle via raw lookahead. A global longest-match
  `>>` would consume two generic closers. The same file handles prefix
  weak projection, while generic bounds also consume `&`.
* The [operator table](../compiler/src/frontend/lexer_vocabulary.h) has no
  gap between addition and comparison. Prefix precedence is currently 11
  in `parser_internal.h`. Merely increasing multiplication to 11 would
  change unary grouping. Preserve casts, switch patterns and coalescing.

## 52.1 One owner per rule

| Decision | Authoritative owner | Consumers and boundaries |
| --- | --- | --- |
| Spelling, exact identity, precedence, arity and operator family | Extend the frontend vocabulary with shared descriptors. Distinguish unary and infix roles at parse time. | Derive comparison membership, binding powers, editor tokens and handbook inventory. Keep the parser responsible for context. No first-character dispatch for unrelated operators. |
| Radix, digits, separators and overflow | One frontend prefix table and one bounded magnitude scanner | Pass the selected radix into normalization. Expose table data to editor generation. Reuse existing range checks in `types/sema_types.c`. Parser, LSP, flags, finals and C consume the resulting token. |
| Scalar width, signedness and bit masks | Extend existing integer type facts in `core/compiler_internal.h` or their shared type owner | Use one descriptor for the eight integers. Share width facts with narrowing and backing checks. Do not infer widths from C host types, enum ordinals or debugger display names. |
| Legal operand combinations, inferred types, count contract and result | A shared semantic operator resolver under `compiler/src/sema` | Select once per concrete expression and specialization. Reuse in discovery, hints, effects, inference, finals and lowering. Keep pure type queries separate from diagnostic publication. No mutable decisions on a shared generic syntax node. |
| Fixed-width bit results and count validation | One pure unsigned-bit kernel shared by compile-time evaluation and emitted runtime helpers | Use a readable runtime fragment or shared header embedded through the existing runtime generator. No parallel handwritten folding algorithm. Return a result or fault status. Compiler and runtime adapt that status to their own diagnostics. |
| Flags identity and declared mask | Existing flags declaration validation and `flags_mask` | Preserve sparsity, high bits, `none`, `all`, `has`, conversions, iteration, switch completeness and existing backing rules. Complement uses the declared mask, integer complement uses the width mask. |
| Fault delivery and cleanup | Existing [arithmetic fault path](../runtime/exceptions/runtime/00_meo_runtime.inc) | Emit temporaries and call the selected helper. Keep cleanup, source mapping, process exit and exported-library failure handling in their existing owners. |

Record owners, adapters and tests in `compiler/rules/owners.json`. Extend
`tests/infrastructure/check_rule_owners.py` with disposable mutations that
retain the legitimate call but add an independent comparator, RHS-width
override, flags recheck in the writer, alternate radix table or local
count mask. Require each mutation to fail for the intended reason. Review
new dependency edges individually. Preserve the public compiler API.

## 52.2 Frontend and literal implementation

1. Keep single angles available to type parsers. Recognize adjacent pairs
   only at an infix site after a complete left operand. Use token source
   ranges, preserve both bytes as one operator span and consume only after
   checking precedence. Test `a<<b`, `a >> b`, `a < < b`, comments inside
   a pair, `<=`, `>=`, nested generic applications, qualified calls,
   type receivers, closed generics followed by a comparison, and three
   closing angles in a real nested type. Reject unsupported assignments
   and triple shifts in expression context without damaging generic parsing.
2. Derive precedence from the vocabulary. Test `1 << 2 + 1`, `x >> 1 >> 2`,
   `~x << n`, `x << n < y`, `(x & mask) != 0`, `&&`, `||`, `??`,
   `&owner`, `T : A & B`, switch expressions and template interpolation.
3. Add approved octal prefixes. Require at least one digit and exactly one
   underscore only between valid digits. Reject `0o`, `0o8`, `0o78`,
   `0o_7`, `0o7_`, `0o7__1`, `0o7.0`, `0o1e2` and suffixes.
   Check overflow before multiplication. Keep unary minus separate, accept
   `int8 min = -0o200;` and reject positive `0o200` for int8.
   Test uint64 maximum and one beyond using independently generated vectors.
4. Preserve exact token text for formatting, ranges and public-source copying.
   Check `parser_enum.c`, flag powers and automatic numbering, module finals,
   switch labels, imported constants, package interfaces and native limits.
   Keep member initializers literal-only under D5.
   Keep runtime string conversions, JSON, TOML, native C and generated C
   escape syntax unchanged.

## 52.3 Semantic and runtime guarantees

* Infer a literal left operand from its integer destination when available,
  otherwise follow existing literal defaulting. A typed left operand retains
  its width. Test independent count widths, generic inference, method returns,
  typed constants, casts, named arguments and nested expressions. Never use
  the count to widen or shrink the result. Distinguish guarded absence from
  integer zero. Reject unresolved weak reads until resolved using `??`.
* Reject floats, bool, char4, strings, ordinary enums, pointers, C-native
  scalar aliases outside the approved integer set and mixed flags. Keep
  generic `integer` distinct from `numeric`, which includes floats. Preserve
  existing specialization timing. Check both accepted and rejected concrete
  instantiations and repeated analysis in one compiler process.
* Define the constant-count domain using existing compile-time expression
  eligibility. Test literals, unary minus, folded arithmetic, imported module
  finals, ordinary locals and nonconstant local finals. Never run user code
  to prove a count. Apply D6 consistently to skipped expressions, static
  analysis, emission and final evaluation.
* Evaluate the left operand then the count exactly once. Check the count
  before narrowing or shifting, including negative signed values and maximum
  uint64. Keep both input values stable across side effects, suspension and
  exceptions. A skipped branch must never perform a runtime shift or fault.
* Compute in explicitly unsigned storage, mask at the Meo width, special-case
  width 64 and count zero and construct sign fill explicitly. Avoid signed
  left shift, shifting by the host width, narrow C promotions, implementation-
  defined negative right shifts and out-of-range signed casts. Reconstruct
  negative signed values by representable arithmetic. Discard shifted-out
  bits as approved in D2, without changing checked addition or multiplication.
* For each width test counts −1, 0, 1, width−1, width, width+1 and maximum
  uint64 against zero, one, all ones, top bit, alternating bits, signed
  extrema and negative odd values. Compare module finals, ordinary code,
  debug and release with an independent arbitrary-precision test oracle.
  Include `-3 >> 1`, complement of zero and unsigned high-bit extraction.
  Exercise the RGB example.
* Preserve uncatchable arithmetic fault behavior and first-error evidence.
  Verify cleanup of owners, weak projections, embedded collection elements,
  tasks, closures and native resources on rejection, allocation denial,
  exception and runtime fault. Verify zero live tracked allocations.
  Run focused generated-C undefined-behavior checks where supported.

## 52.4 Handbook, LSP, debugging and VS Code

* **Handbook.** Make [operators](../docs/language/operators.md) the owner
  of precedence, masks and shifts. [Types](../docs/language/types.md) owns
  radix and ranges. Update lexical exclusions, symbol links, generics,
  final values, type capabilities, arithmetic fault guidance and migration
  notes. Include runnable permissions and bit-packing examples with expected
  output and targeted failures. Explain that `0755` is decimal. Remove
  obsolete Phase 51 rejections from current docs only.
* **LSP.** Use compiler token ranges and resolved types for hover, signature
  help, semantic tokens and diagnostics. Verify incremental edits from
  `0o` to `0o755`, from comparison to shift and back, nested generic repair,
  unfinished RHS, files with Unicode before the operator, UTF-16 locations,
  cancellation, alias imports and stale-diagnostic removal. No second parser.
* **Debugging.** Verify breakpoints, stepping, source-map ranges, signed
  and unsigned local values, flags display and the correct source line on
  count faults. Keep watches read-only. The bounded decimal indexes in
  `driver/debug/debug_evaluate.c` are a separate path grammar. Do not
  evaluate arbitrary shifts or interpret octal watch indexes implicitly.
  Test expressions in the debugged program and inspect the resulting locals.
* **VS Code.** Generate TextMate from shared vocabulary and radix facts in
  `scripts/generate_meo_textmate.py`. Cover longest match, malformed digits,
  comments, strings, templates, identifier boundaries and generic closers.
  TextMate is lexical only. Defer contextual errors to LSP. Check generated
  asset freshness, package the VSIX and test real projects in both installed
  extension hosts, including debug launch and repair.

## 52.5 Migration and qualification

1. Replace the blanket rejections in
   [syntax_contract.py](../tests/language/syntax/syntax_contract.py) and
   [rejection_cases.json](../tests/language/diagnostics/rejection_cases.json)
   with accepted examples and meaningful invalid-count or malformed-literal
   cases. Keep a real `meo create cli` project that builds, runs, fails,
   preserves its executable and map, repairs and reruns in both profiles.
2. Update [flags_tests.py](../tests/tooling/cli/flags_tests.py) and its
   legacy infrastructure entry. Keep cross-type and undeclared-bit failures.
   Replace stale nullable coverage with the Phase 48 diagnostic and an actual
   guarded flags test. Add flags and integer coverage to the current inventory.
   Extend the [library project tests](../tests/stdlib/packages/library_projects_tests.py)
   for source spelling and downstream imports. Audit stdlib, Meow packages,
   scaffolds, binding and package tools. No unrelated rewrites.
3. Run quick tests first, architecture, rule-owner mutations, inventory,
   handbook links and examples, full rejection suite, numeric boundaries,
   flags, generics, final values, cleanup and installed-package checks.
   Add an independent oracle suite and focused LSP, DAP and VSIX tests.
   Exercise packaging, Meow bootstrap and CLI creation from a clean ZIP.
4. Serialize Windows x64 and WSL Linux test groups. Qualify experimental
   macOS arm64 separately before refreshing the shared three-host development
   pin. Keep one active and one rollback compiler. Stop on alarms. No stress,
   live TCP or historical 10.10 reruns without explicit authorization.
5. Close with approved decisions, changed acceptance cases, host commands,
   tool versions and separate pass, fail, skip and unsupported results.
   Require consistent results across constant and dynamic paths, debug and
   release, CLI and editor, plus no unexplained changes to preexisting valid
   sources. Update the roadmap, status and verification record at that time.

## Verification record

The compiler and runtime use the same [unsigned calculation](../compiler/src/core/bit_result.h).
The runtime generator embeds that source. The compiler translates invalid
constant counts into diagnostics and generated programs use the existing
arithmetic fault path. Operator families and radix prefixes come from the
[lexer vocabulary](../compiler/src/frontend/lexer_vocabulary.h).
The [owner registry](../compiler/rules/owners.json) and mutation controls
cover classification, independent count typing and the lowering boundary.

Run the [integer regression](../tests/language/syntax/integer_bits.py) with
`--compiler <installed-meo> --memory` for real projects, Python result
comparisons, the count matrix, allocator failures and runtime fault cleanup.
The [frontend probe](../tests/compiler/analysis/providers/frontend_probe.h)
checks exact two-byte spans without merging generic closers in the lexer.
The debugger converts LLDB character previews back to decimal for Meo
byte locals. Watches still accept only read-only paths.

### Windows x64

The local candidate passed integer checks with debug and release output,
rollback, skipped constant errors and dynamic faults. A shift fault with a
live owner, embedded child and weak observer ended with zero tracked bytes.
The allocation probe covered all 13 runtime allocation points in both
failure modes and 173 compiler allocation failures. All nine analysis
probes passed after updating the previous precedence expectations.
The LSP diagnostic, rename, presentation and formatting tests, debugger
evaluation, VS Code commands and both installed VSIX hosts passed.

The package check exposed a stale comparison of two guarded reads in
`std.testing.equalStrings`. Revision 74 resolves each read once and raises
an assertion on missing storage. The library project compares equivalent
decimal, hex and octal exports and preserves the octal spelling on format.
The project, offline native adapters, allocation denial and recovery passed.
All 15 installed package projects passed with revision 74. The handbook
runner passed 49 output and six diagnostic examples, classified 97 excerpts,
and skipped 25 examples requiring external prerequisites.

### Final reruns with revision 74

The typed-count regression covers `1 << (limit - 1)` and
`1 << (1 + limit)` with a uint8 module final. Both paths use the count
expression's own type hint. The Windows x64 and WSL Linux x64 source builds
each passed all 50 quick groups with host-specific candidate pins, the 64
left/count type combinations, allocation and fault checks, final-value
regressions, Meow projects, cache recovery and debugger evaluation.
Both hosts also passed 772 diagnostic rejections and the generic matrix
(517 accepted, 1,378 rejected) during the phase. WSL repeated both suites
after the typed-count fix.

The Linux installed package suite used the downloaded toolchain for native
inspection. All 15 package projects, the sanitized library regression,
handbook examples, editor delegation and commands passed. WSL used the
combined candidate pin to rebuild Meow from the Linux ZIP and then its
isolated compiler cache. The bundled compiler passed the integer matrix,
memory and LLDB evaluation tests again.

### Three-host qualification

[Actions run 53270085144](https://github.com/ngotrungdao/meo/actions/runs/53270085144)
passed all six jobs for `60200592`. Windows x64, Linux x64 and experimental
macOS arm64 passed quick tests, analysis probes and clean installation
checks with the packaged compiler, package tool, binding author and Meow.
Each installed job checked one PATH entry, rollback, native DAP and both
VS Code extension hosts. The packaged VSIX matched the checkout.

The [development pin](../meow/bootstrap/compiler-pin.json) combines the
three archive records after verification of the source fingerprint,
seed identities, 147 compiler and stdlib files per host, and the toolchain
hashes. The earlier analysis probe failure was a stale precedence table.
The final build also fixes count inference for expressions with typed
module constants. No release was published. Stress, live TCP and the
historical 10.10 rerun were excluded.
